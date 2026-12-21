/*
 * WT32-ETH01 PPP-to-Ethernet router
 *
 * UART2 (TX=IO17, RX=IO5) runs a PPP *server*. The peer (e.g. NetBSD pppd)
 * gets PPP_PEER_ADDR; traffic is NATed out of the LAN8720 Ethernet port,
 * which takes its own address via DHCP.
 *
 * An SH1107 OLED on I2C (the same card as SBC-3's), if fitted, shows the
 * Ethernet address and the state of the PPP link.
 *
 * Target: ESP-IDF v5.3 - v5.5.
 */
#include <stdio.h>
#include <string.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_eth.h"

#include "lwip/ip4_addr.h"
#include "lwip/lwip_napt.h"
#include "lwip/prot/ip.h"          /* IP_PROTO_UDP */
#include "netif/ppp/pppapi.h"
#include "netif/ppp/pppos.h"

#include "oled_status.h"

static const char *TAG = "pppr";

/* ---- Configuration ---------------------------------------------------- */

#define PPP_UART        UART_NUM_2
#define PPP_TX_GPIO     17          /* header pin "TXD" -> 68k RxD */
#define PPP_RX_GPIO     5           /* header pin "RXD" <- 68k TxD (3.3V only!) */
#define PPP_BAUD        230400

/* Hardware handshake from the SBC3 (carrier board v1.1, header J6).
 * The SBC3's /RTSB arrives on J6 pin 2 ("CTS") and is buffered by U2C onto
 * IO36, used here as UART2's CTS input: when the SBC3 negates /RTSB the ESP32
 * stops sending. The SBC3 header has no handshake line in the other
 * direction, so there is no RTS output. */
#define PPP_USE_CTS     1
#define PPP_CTS_GPIO    36          /* input-only pin, driven by U2C */

/* Point-to-point addresses: pick a subnet not used on your LAN. */
#define PPP_LOCAL_ADDR  "10.42.0.1"
#define PPP_PEER_ADDR   "10.42.0.2"
#define PPP_FALLBACK_DNS "1.1.1.1"

/* Status display (optional): SH1107 on I2C. */
#define OLED_SDA_GPIO   4
#define OLED_SCL_GPIO   14

/* WT32-ETH01 Ethernet wiring */
#define ETH_PHY_ADDR    1
#define ETH_MDC_GPIO    23
#define ETH_MDIO_GPIO   18
#define ETH_OSC_EN_GPIO 16          /* enables the 50 MHz oscillator feeding GPIO0 */

/* ---------------------------------------------------------------------- */

static ppp_pcb *ppp;
static struct netif ppp_if;
static esp_netif_t *eth_netif;
static EventGroupHandle_t ev;
#define EV_PPP_DOWN BIT0

/* ---- Status display ---------------------------------------------------- */

/*
 * Line 0  title           Line 4  PPP state
 * Line 1  Ethernet state  Line 5  our PPP address
 * Line 2  Ethernet IP/nn  Line 6  peer's address
 * Line 3  SBC3 UART speed Line 7  DNS given to the peer
 *
 * Once anything has moved on the UART, line 3 shows the byte counts each
 * way instead, and the SBC3's handshake (CTS: "go", or "hold" when it has
 * asked us to stop sending), for seeing which way a link isn't working.
 */
enum { L_TITLE, L_ETH, L_ETH_IP, L_UART, L_PPP, L_PPP_ME, L_PPP_PEER, L_PPP_DNS };

/* Ethernet address as a.b.c.d/nn. The display is 16 characters wide, so for
 * long addresses (e.g. 192.168.100.200/24) the /nn moves to the end of the
 * Ethernet state line instead of being cut off. */
static void show_eth_address(const esp_netif_ip_info_t *ip)
{
    char addr[24];
    int prefix = __builtin_popcount(ip->netmask.addr);   /* 255.255.255.0 -> 24 */

    snprintf(addr, sizeof(addr), IPSTR "/%d", IP2STR(&ip->ip), prefix);
    if (strlen(addr) <= OLED_COLUMNS) {
        oled_status_line(L_ETH, "Ethernet up");
        oled_status_line(L_ETH_IP, "%s", addr);
    } else {
        oled_status_line(L_ETH, "Ethernet up  /%d", prefix);
        oled_status_line(L_ETH_IP, IPSTR, IP2STR(&ip->ip));
    }
}

static void show_ppp_addresses(const char *me, const char *peer)
{
    oled_status_line(L_PPP_ME, "me   %s", me);
    oled_status_line(L_PPP_PEER, "peer %s", peer);
}

/* Bytes each way on the UART, for the display */
static volatile uint32_t uart_rx_bytes, uart_tx_bytes;

/* lwIP -> UART */
static u32_t ppp_output_cb(ppp_pcb *pcb, const void *data, u32_t len, void *ctx)
{
    int n = uart_write_bytes(PPP_UART, data, len);
    if (n > 0) uart_tx_bytes += n;
    return n < 0 ? 0 : (u32_t)n;
}

/* Line 3: "r<received> t<sent> go|hold", about once a second, while they
 * change. (The counts wrap at 100000 to fit the 16 characters.) */
static void show_uart_counts(void)
{
    static uint32_t last_rx, last_tx;
    static int last_cts = -1;
    int cts = 1;

#if PPP_USE_CTS
    cts = gpio_get_level(PPP_CTS_GPIO) == 0;    /* /RTSB low = go */
#endif
    if (uart_rx_bytes == last_rx && uart_tx_bytes == last_tx && cts == last_cts)
        return;
    if (uart_rx_bytes == 0 && uart_tx_bytes == 0 && cts) return;
    last_rx = uart_rx_bytes;
    last_tx = uart_tx_bytes;
    last_cts = cts;
    oled_status_line(L_UART, "r%lu t%lu %s", (unsigned long)(last_rx % 100000),
                     (unsigned long)(last_tx % 100000), cts ? "go" : "hold");
}

/* Runs in the lwIP tcpip thread. */
static void ppp_status_cb(ppp_pcb *pcb, int err, void *ctx)
{
    struct netif *nif = ppp_netif(pcb);

    if (err == PPPERR_NONE) {
        ESP_LOGI(TAG, "PPP up: local %s", ip4addr_ntoa(netif_ip4_addr(nif)));
        ESP_LOGI(TAG, "        peer  %s", ip4addr_ntoa(netif_ip4_gw(nif)));
        oled_status_line(L_PPP, "PPP up");
        {
            char me[16];
            /* ip4addr_ntoa uses one static buffer, so copy the first */
            strlcpy(me, ip4addr_ntoa(netif_ip4_addr(nif)), sizeof(me));
            show_ppp_addresses(me, ip4addr_ntoa(netif_ip4_gw(nif)));
        }
        /* NAT everything that arrives on the PPP interface. */
        ip_napt_enable(netif_ip4_addr(nif)->addr, 1);

        /* NAPT won't start a mapping for UDP from a port below 1024: it
         * takes that for a server's reply and answers "port unreachable".
         * A name server on the peer (Minix's nonamed) asks its upstream
         * servers from port 53, so map our Ethernet address's port 53 to
         * the peer's, both ways.
         */
        {
            esp_netif_ip_info_t eth;

            if (esp_netif_get_ip_info(eth_netif, &eth) == ESP_OK && eth.ip.addr != 0 &&
                ip_portmap_add(IP_PROTO_UDP, eth.ip.addr, 53,
                               netif_ip4_gw(nif)->addr, 53)) {
                ESP_LOGI(TAG, "UDP port 53 mapped to the peer");
            } else {
                ESP_LOGW(TAG, "couldn't map UDP port 53 to the peer");
            }
        }
        return;
    }

    ip_portmap_remove(IP_PROTO_UDP, 53);
    ESP_LOGW(TAG, "PPP down (err %d), will listen again", err);
    oled_status_line(L_PPP, "PPP down");
    xEventGroupSetBits(ev, EV_PPP_DOWN);
}

/* UART -> lwIP */
static void uart_rx_task(void *arg)
{
    static uint8_t buf[512];
    TickType_t shown = xTaskGetTickCount();

    for (;;) {
        int n = uart_read_bytes(PPP_UART, buf, sizeof(buf), pdMS_TO_TICKS(10));
        if (n > 0) {
            uart_rx_bytes += n;
            pppos_input_tcpip(ppp, buf, n);
        }
        if (xTaskGetTickCount() - shown >= pdMS_TO_TICKS(1000)) {
            shown = xTaskGetTickCount();
            show_uart_counts();
        }
    }
}

static void uart_init(void)
{
    uart_config_t cfg = {
        .baud_rate = PPP_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
#if PPP_USE_CTS
        .flow_ctrl = UART_HW_FLOWCTRL_CTS,
#else
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
#endif
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(PPP_UART, 4096, 4096, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(PPP_UART, &cfg));
#if PPP_USE_CTS
    ESP_ERROR_CHECK(uart_set_pin(PPP_UART, PPP_TX_GPIO, PPP_RX_GPIO,
                                 UART_PIN_NO_CHANGE, PPP_CTS_GPIO));
#else
    ESP_ERROR_CHECK(uart_set_pin(PPP_UART, PPP_TX_GPIO, PPP_RX_GPIO,
                                 UART_PIN_NO_CHANGE, UART_PIN_NO_CHANGE));
#endif
}

static void eth_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == ETH_EVENT && id == ETHERNET_EVENT_CONNECTED) {
        ESP_LOGI(TAG, "Ethernet link up");
        oled_status_line(L_ETH, "Waiting for DHCP");
    }
    if (base == ETH_EVENT && id == ETHERNET_EVENT_DISCONNECTED) {
        ESP_LOGW(TAG, "Ethernet link down");
        oled_status_line(L_ETH, "Ethernet down");
        oled_status_blank(L_ETH_IP);
    }
    if (base == IP_EVENT && id == IP_EVENT_ETH_GOT_IP) {
        ip_event_got_ip_t *e = data;
        ESP_LOGI(TAG, "Ethernet IP " IPSTR "/%d", IP2STR(&e->ip_info.ip),
                 __builtin_popcount(e->ip_info.netmask.addr));
        show_eth_address(&e->ip_info);
    }
    if (base == IP_EVENT && id == IP_EVENT_ETH_LOST_IP) {
        oled_status_line(L_ETH, "Lost DHCP lease");
        oled_status_blank(L_ETH_IP);
    }
}

static void eth_init(void)
{
    /* Power up the external 50 MHz RMII clock oscillator. */
    gpio_reset_pin(ETH_OSC_EN_GPIO);
    gpio_set_direction(ETH_OSC_EN_GPIO, GPIO_MODE_OUTPUT);
    gpio_set_level(ETH_OSC_EN_GPIO, 1);
    vTaskDelay(pdMS_TO_TICKS(10));

    eth_mac_config_t mac_cfg = ETH_MAC_DEFAULT_CONFIG();
    eth_esp32_emac_config_t emac_cfg = ETH_ESP32_EMAC_DEFAULT_CONFIG();
    emac_cfg.smi_gpio.mdc_num  = ETH_MDC_GPIO;
    emac_cfg.smi_gpio.mdio_num = ETH_MDIO_GPIO;
    emac_cfg.clock_config.rmii.clock_mode = EMAC_CLK_EXT_IN;
    emac_cfg.clock_config.rmii.clock_gpio = EMAC_CLK_IN_GPIO;   /* GPIO0 */
    esp_eth_mac_t *mac = esp_eth_mac_new_esp32(&emac_cfg, &mac_cfg);

    eth_phy_config_t phy_cfg = ETH_PHY_DEFAULT_CONFIG();
    phy_cfg.phy_addr = ETH_PHY_ADDR;
    phy_cfg.reset_gpio_num = -1;
    esp_eth_phy_t *phy = esp_eth_phy_new_lan87xx(&phy_cfg);

    esp_eth_config_t cfg = ETH_DEFAULT_CONFIG(mac, phy);
    esp_eth_handle_t eth;
    ESP_ERROR_CHECK(esp_eth_driver_install(&cfg, &eth));

    esp_netif_config_t ncfg = ESP_NETIF_DEFAULT_ETH();
    eth_netif = esp_netif_new(&ncfg);
    ESP_ERROR_CHECK(esp_netif_attach(eth_netif, esp_eth_new_netif_glue(eth)));

    ESP_ERROR_CHECK(esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, eth_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, eth_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_LOST_IP, eth_event_handler, NULL));
    ESP_ERROR_CHECK(esp_eth_start(eth));
}

/* Must be called while the PPP link is dead. */
static void ppp_configure(void)
{
    ip4_addr_t a;

    ip4addr_aton(PPP_LOCAL_ADDR, &a);
    ppp_set_ipcp_ouraddr(ppp, &a);
    ip4addr_aton(PPP_PEER_ADDR, &a);
    ppp_set_ipcp_hisaddr(ppp, &a);

    /* Hand the peer the DNS server we learned from DHCP, if any. */
    esp_netif_dns_info_t dns = {0};
    if (esp_netif_get_dns_info(eth_netif, ESP_NETIF_DNS_MAIN, &dns) == ESP_OK &&
        dns.ip.u_addr.ip4.addr != 0) {
        a.addr = dns.ip.u_addr.ip4.addr;
    } else {
        ip4addr_aton(PPP_FALLBACK_DNS, &a);
    }
    ppp_set_ipcp_dnsaddr(ppp, 0, &a);
    oled_status_line(L_PPP_DNS, "dns  %s", ip4addr_ntoa(&a));

    /* And the second, if DHCP gave one. */
    if (esp_netif_get_dns_info(eth_netif, ESP_NETIF_DNS_BACKUP, &dns) == ESP_OK &&
        dns.ip.u_addr.ip4.addr != 0) {
        a.addr = dns.ip.u_addr.ip4.addr;
        ppp_set_ipcp_dnsaddr(ppp, 1, &a);
    }

#if PPP_AUTH_SUPPORT
    ppp_set_auth(ppp, PPPAUTHTYPE_NONE, NULL, NULL);
    ppp_set_auth_required(ppp, 0);
#endif
}

void app_main(void)
{
    ev = xEventGroupCreate();

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    if (oled_status_init(OLED_SDA_GPIO, OLED_SCL_GPIO) == ESP_OK) {
        oled_status_line(L_TITLE, "PPP router");
        oled_status_inverse(L_TITLE, true);
        oled_status_line(L_ETH, "Ethernet down");
        oled_status_line(L_UART, "SBC3 %d baud", PPP_BAUD);
    }

    eth_init();
    uart_init();

    ppp = pppapi_pppos_create(&ppp_if, ppp_output_cb, ppp_status_cb, NULL);
    if (!ppp) {
        ESP_LOGE(TAG, "pppapi_pppos_create failed");
        return;
    }

    xTaskCreate(uart_rx_task, "ppp_rx", 4096, NULL, 12, NULL);

    for (;;) {
        ppp_configure();
        ESP_LOGI(TAG, "PPP listening on UART%d @ %d", PPP_UART, PPP_BAUD);
        oled_status_line(L_PPP, "PPP listening");
        show_ppp_addresses(PPP_LOCAL_ADDR, PPP_PEER_ADDR);
        pppapi_listen(ppp);

        xEventGroupWaitBits(ev, EV_PPP_DOWN, pdTRUE, pdFALSE, portMAX_DELAY);
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}