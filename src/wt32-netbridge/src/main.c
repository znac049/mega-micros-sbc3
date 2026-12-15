/*
 * WT32-ETH01 network bridge for Mega-DOS
 *
 * UART2 (TX=IO17, RX=IO5) takes text requests from the SBC's SER2 and
 * answers them in CRC-checked, acknowledged frames (see PROTOCOL.md).
 * All of the networking - DHCP, DNS, TCP, TLS, redirects, chunked
 * encoding - happens here, so the 68030 only ever sees the body.
 *
 * Requests:
 *   #GET <url>     fetch a URL over HTTP or HTTPS
 *   #INFO          report the bridge's version and network state
 *
 * An SH1107 OLED on I2C (the same card as SBC-3's), if fitted, shows the
 * IP address and what the bridge is doing.
 *
 * Target: ESP-IDF v5.3 - v5.5 (PlatformIO espressif32 @ 6.13.0).
 */
#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/event_groups.h"
#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_log.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_eth.h"
#include "esp_http_client.h"
#include "esp_crt_bundle.h"

#include "netbridge_proto.h"
#include "oled_status.h"

static const char *TAG = "nbridge";

#define FW_VERSION      "1.0"

/* ---- Configuration ---------------------------------------------------- */

#define NB_UART         UART_NUM_2
#define NB_TX_GPIO      17          /* header pin "TXD" -> 68k RxD */
#define NB_RX_GPIO      5           /* header pin "RXD" <- 68k TxD (3.3V only!) */
#define NB_BAUD         230400      /* must match "ser2 baud" on the SBC */

/* CTS: the bridge stops sending while the 68k's RTS (OP1) is deasserted.
 * SER2 only has a 16 byte receive buffer, so this is strongly recommended.
 * Same pin as the PPP router, so the same cable works for both. */
#define NB_USE_CTS      1
#define NB_CTS_GPIO     15          /* ESP CTS in <- 68k RTS out (3.3V only!) */

#define HTTP_TIMEOUT_MS     20000
#define HTTP_MAX_REDIRECTS  10
#define NET_WAIT_MS         15000   /* how long a request waits for an IP */

#define ACK_TIMEOUT_MS      3000    /* host may be writing to CF meanwhile */
#define MAX_TRIES           10

/* Status display (optional): SH1107 on I2C. IO32/IO33 are the header pins
 * marked CFG and 485_EN; neither is used for anything else here. */
#define OLED_SDA_GPIO   33
#define OLED_SCL_GPIO   32

/* WT32-ETH01 Ethernet wiring */
#define ETH_PHY_ADDR    1
#define ETH_MDC_GPIO    23
#define ETH_MDIO_GPIO   18
#define ETH_OSC_EN_GPIO 16          /* enables the 50 MHz oscillator feeding GPIO0 */

/* ---------------------------------------------------------------------- */

static esp_netif_t *eth_netif;
static EventGroupHandle_t net_ev;
#define EV_GOT_IP   BIT0
#define EV_LINK_UP  BIT1

/* ---- Frames ----------------------------------------------------------- */

#define L_RESULT_LINE   7       /* status display line for results */

typedef enum { TX_OK, TX_ABORTED, TX_FAILED } tx_result_t;

static uint8_t seq;                                 /* per request */
static uint8_t frame_buf[NB_MAX_PAYLOAD + NB_FRAME_OVERHEAD];

static uint16_t crc16_xmodem(const uint8_t *p, size_t n)
{
    uint16_t crc = 0;
    while (n--) {
        crc ^= (uint16_t)(*p++) << 8;
        for (int i = 0; i < 8; i++) {
            crc = (crc & 0x8000) ? (uint16_t)((crc << 1) ^ 0x1021) : (uint16_t)(crc << 1);
        }
    }
    return crc;
}

/*
 * Wait for the host to acknowledge frame number s. Anything that isn't
 * ACK, NAK or CAN is ignored: the host's stderr also goes to SER2, so
 * stray text can turn up here.
 */
static tx_result_t wait_ack(uint8_t s)
{
    TickType_t start = xTaskGetTickCount();
    TickType_t limit = pdMS_TO_TICKS(ACK_TIMEOUT_MS);
    uint8_t c;

    while ((xTaskGetTickCount() - start) < limit) {
        if (uart_read_bytes(NB_UART, &c, 1, pdMS_TO_TICKS(50)) != 1) {
            continue;
        }
        if (c == NB_CAN) {
            return TX_ABORTED;
        }
        if (c == NB_NAK) {
            return TX_FAILED;               /* resend now */
        }
        if (c == NB_ACK) {
            uint8_t got;
            if (uart_read_bytes(NB_UART, &got, 1, pdMS_TO_TICKS(500)) == 1 && got == s) {
                return TX_OK;
            }
            /* An ACK for some other frame: keep waiting */
        }
    }
    return TX_FAILED;
}

static tx_result_t send_frame(uint8_t type, const void *payload, uint16_t len)
{
    uint8_t *f = frame_buf;

    f[0] = NB_SOH;
    f[1] = type;
    f[2] = seq;
    f[3] = (uint8_t)(len >> 8);
    f[4] = (uint8_t)len;
    if (len) {
        memcpy(&f[5], payload, len);
    }
    uint16_t crc = crc16_xmodem(&f[1], 4 + len);
    f[5 + len] = (uint8_t)(crc >> 8);
    f[6 + len] = (uint8_t)crc;

    for (int tries = 0; tries < MAX_TRIES; tries++) {
        /* Drop anything stale (old NAKs, stderr noise) so it can't be
         * taken as the answer to this frame */
        uart_flush_input(NB_UART);
        uart_write_bytes(NB_UART, f, len + NB_FRAME_OVERHEAD);

        tx_result_t r = wait_ack(seq);
        if (r == TX_OK) {
            seq++;
            return TX_OK;
        }
        if (r == TX_ABORTED) {
            ESP_LOGW(TAG, "host cancelled");
            return TX_ABORTED;
        }
        ESP_LOGW(TAG, "frame %u '%c' not acknowledged, try %d", seq, type, tries + 1);
    }
    return TX_FAILED;
}

static void send_text(uint8_t type, const char *fmt, ...)
{
    char msg[256];
    va_list ap;

    va_start(ap, fmt);
    int n = vsnprintf(msg, sizeof(msg), fmt, ap);
    va_end(ap);
    if (n < 0) {
        n = 0;
    }
    if (n >= (int)sizeof(msg)) {
        n = sizeof(msg) - 1;
    }
    ESP_LOGI(TAG, "%c: %s", type, msg);
    if (type == NB_F_ERROR) {
        oled_status_line(L_RESULT_LINE, "%s", msg);
    }
    send_frame(type, msg, (uint16_t)n);
}

static void put_be32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24);
    p[1] = (uint8_t)(v >> 16);
    p[2] = (uint8_t)(v >> 8);
    p[3] = (uint8_t)v;
}

/* ---- Status display ---------------------------------------------------- */

/*
 * Line 0  title          Line 4  "Last request"
 * Line 1  Ethernet state Line 5  what it was
 * Line 2  IP address     Line 6  host
 * Line 3                 Line 7  progress / result
 */
enum { L_TITLE, L_ETH, L_IP, L_REQ = 4, L_WHAT, L_HOST, L_RESULT = L_RESULT_LINE };

static void show_network(void)
{
    EventBits_t b = xEventGroupGetBits(net_ev);
    esp_netif_ip_info_t ip = {0};

    if (!(b & EV_LINK_UP)) {
        oled_status_line(L_ETH, "Ethernet down");
        oled_status_blank(L_IP);
        return;
    }
    if (!(b & EV_GOT_IP)) {
        oled_status_line(L_ETH, "Waiting for DHCP");
        oled_status_blank(L_IP);
        return;
    }
    esp_netif_get_ip_info(eth_netif, &ip);
    oled_status_line(L_ETH, "Ethernet up");
    oled_status_line(L_IP, IPSTR, IP2STR(&ip.ip));
}

/* The host part of a URL, for the display */
static void show_host(const char *url)
{
    const char *p = strstr(url, "://");
    p = p ? p + 3 : url;
    int n = (int)strcspn(p, "/?#:");
    oled_status_line(L_HOST, "%.*s", n, p);
}

/* 12345, 123K, 12.3M: fits in the 16 columns with a label */
static void fmt_size(char *buf, size_t n, uint32_t v)
{
    if (v < 100000) {
        snprintf(buf, n, "%u", (unsigned)v);
    } else if (v < 10000000) {
        snprintf(buf, n, "%uK", (unsigned)(v / 1024));
    } else {
        snprintf(buf, n, "%u.%uM", (unsigned)(v >> 20), (unsigned)(((v & 0xFFFFF) * 10) >> 20));
    }
}

static void show_progress(uint32_t got, int64_t length)
{
    char a[12], b[12];

    fmt_size(a, sizeof(a), got);
    if (length > 0) {
        fmt_size(b, sizeof(b), (uint32_t)length);
        oled_status_line(L_RESULT, "%s/%s", a, b);
    } else {
        oled_status_line(L_RESULT, "%s bytes", a);
    }
}

/* ---- Requests --------------------------------------------------------- */

static bool wait_for_network(void)
{
    EventBits_t b = xEventGroupWaitBits(net_ev, EV_GOT_IP, pdFALSE, pdFALSE,
                                        pdMS_TO_TICKS(NET_WAIT_MS));
    return (b & EV_GOT_IP) != 0;
}

static bool is_redirect(int status)
{
    return status == 301 || status == 302 || status == 303 ||
           status == 307 || status == 308;
}

/* Read until buf is full or the body ends. Returns bytes read, or -1. */
static int read_full(esp_http_client_handle_t c, uint8_t *buf, int want)
{
    int got = 0;
    while (got < want) {
        int n = esp_http_client_read(c, (char *)buf + got, want - got);
        if (n < 0) {
            return -1;
        }
        if (n == 0) {
            break;
        }
        got += n;
    }
    return got;
}

static void do_get(const char *url)
{
    static uint8_t body[NB_MAX_PAYLOAD];

    oled_status_line(L_WHAT, "GET");
    show_host(url);
    oled_status_line(L_RESULT, "Connecting...");

    if (strncasecmp(url, "http://", 7) != 0 && strncasecmp(url, "https://", 8) != 0) {
        send_text(NB_F_ERROR, "only http:// and https:// URLs are supported");
        return;
    }
    if (!wait_for_network()) {
        send_text(NB_F_ERROR, "network is down (no Ethernet link or no DHCP address)");
        return;
    }

    esp_http_client_config_t cfg = {
        .url = url,
        .timeout_ms = HTTP_TIMEOUT_MS,
        .crt_bundle_attach = esp_crt_bundle_attach,
        .buffer_size = 2048,
        .buffer_size_tx = 2048,             /* long URLs and redirects */
        .user_agent = "Mega-DOS-wget/" FW_VERSION,
        .max_redirection_count = HTTP_MAX_REDIRECTS,
    };
    esp_http_client_handle_t c = esp_http_client_init(&cfg);
    if (!c) {
        send_text(NB_F_ERROR, "out of memory");
        return;
    }
    /* Never compressed: the 68k gets the bytes as they are on the server */
    esp_http_client_set_header(c, "Accept-Encoding", "identity");

    int status = 0;
    int64_t length = -1;
    int redirects = 0;

    /* The streaming API doesn't follow redirects itself */
    for (;;) {
        esp_err_t err = esp_http_client_open(c, 0);
        if (err != ESP_OK) {
            send_text(NB_F_ERROR, "can't connect: %s", esp_err_to_name(err));
            goto out;
        }
        length = esp_http_client_fetch_headers(c);
        if (length < 0) {
            send_text(NB_F_ERROR, "no response from the server");
            goto out;
        }
        status = esp_http_client_get_status_code(c);
        if (!is_redirect(status)) {
            break;
        }
        if (++redirects > HTTP_MAX_REDIRECTS) {
            send_text(NB_F_ERROR, "too many redirects");
            goto out;
        }
        esp_http_client_flush_response(c, NULL);
        if (esp_http_client_set_redirection(c) != ESP_OK) {
            send_text(NB_F_ERROR, "HTTP %d without a usable Location", status);
            goto out;
        }
        ESP_LOGI(TAG, "redirect %d", status);
    }

    if (length == 0) {
        /* fetch_headers gives 0 both for "Content-Length: 0" and for no
         * length at all (chunked, or ended by closing the connection) */
        length = (esp_http_client_get_content_length(c) == 0) ? 0 : -1;
    }

    uint8_t hdr[6];
    hdr[0] = (uint8_t)(status >> 8);
    hdr[1] = (uint8_t)status;
    put_be32(&hdr[2], (length < 0 || length > 0xFFFFFFFELL) ? NB_UNKNOWN_LEN : (uint32_t)length);
    ESP_LOGI(TAG, "HTTP %d, length %lld", status, (long long)length);
    oled_status_line(L_WHAT, "GET  HTTP %d", status);

    /* The host answers the header with CAN if it doesn't want the body
     * (an error status, say) */
    if (send_frame(NB_F_HEADER, hdr, sizeof(hdr)) != TX_OK) {
        oled_status_line(L_RESULT, (status / 100 == 2) ? "Host cancelled" : "Not fetched");
        goto out;
    }

    uint32_t total = 0;
    for (;;) {
        int n = read_full(c, body, sizeof(body));
        if (n < 0) {
            send_text(NB_F_ERROR, "connection lost after %u bytes", (unsigned)total);
            goto out;
        }
        if (n == 0) {
            break;
        }
        if (send_frame(NB_F_DATA, body, (uint16_t)n) != TX_OK) {
            oled_status_line(L_RESULT, "Host stopped");
            goto out;
        }
        total += (uint32_t)n;
        show_progress(total, length);
    }

    if (length >= 0 && (int64_t)total != length) {
        send_text(NB_F_ERROR, "short body: got %u of %lld bytes", (unsigned)total, (long long)length);
        goto out;
    }

    uint8_t end[4];
    put_be32(end, total);
    send_frame(NB_F_END, end, sizeof(end));
    ESP_LOGI(TAG, "done, %u bytes", (unsigned)total);
    {
        char sz[12];
        fmt_size(sz, sizeof(sz), total);
        oled_status_line(L_RESULT, "Done, %s", sz);
    }

out:
    esp_http_client_cleanup(c);
}

static void do_info(void)
{
    esp_netif_ip_info_t ip = {0};
    esp_netif_dns_info_t dns = {0};
    EventBits_t b = xEventGroupGetBits(net_ev);

    esp_netif_get_ip_info(eth_netif, &ip);
    esp_netif_get_dns_info(eth_netif, ESP_NETIF_DNS_MAIN, &dns);

    send_text(NB_F_INFO,
              "netbridge %s (protocol %d), Ethernet link %s\n"
              "IP " IPSTR "  mask " IPSTR "  gw " IPSTR "  dns " IPSTR,
              FW_VERSION, NB_PROTO_VERSION,
              (b & EV_LINK_UP) ? "up" : "down",
              IP2STR(&ip.ip), IP2STR(&ip.netmask), IP2STR(&ip.gw),
              IP2STR(&dns.ip.u_addr.ip4));
}

static void handle_request(char *line)
{
    char *arg = strchr(line, ' ');
    if (arg) {
        *arg++ = '\0';
        while (*arg == ' ') {
            arg++;
        }
    }

    seq = 0;
    ESP_LOGI(TAG, "request: %s %s", line, arg ? arg : "");

    if (strcasecmp(line, "GET") == 0 && arg && *arg) {
        do_get(arg);
    } else if (strcasecmp(line, "INFO") == 0) {
        oled_status_line(L_WHAT, "INFO");
        oled_status_blank(L_HOST);
        oled_status_blank(L_RESULT);
        do_info();
    } else {
        send_text(NB_F_ERROR, "unknown request '%s'", line);
    }
}

/*
 * Requests are lines starting with '#'. Everything else is ignored, which
 * covers stray stderr output from programs and left-over ACK/NAK/CAN bytes.
 */
static void request_task(void *arg)
{
    static char line[NB_MAX_REQUEST + 1];
    int len = -1;                       /* -1: waiting for '#' */
    uint8_t c;

    for (;;) {
        if (uart_read_bytes(NB_UART, &c, 1, portMAX_DELAY) != 1) {
            continue;
        }
        if (len < 0) {
            if (c == NB_REQ_START) {
                len = 0;
            }
            continue;
        }
        if (c == '\r' || c == '\n') {
            line[len] = '\0';
            if (len > 0) {
                handle_request(line);
            }
            len = -1;
        } else if (c == NB_CAN || c == NB_REQ_START) {
            len = (c == NB_REQ_START) ? 0 : -1;     /* start again */
        } else if (len < NB_MAX_REQUEST) {
            line[len++] = (char)c;
        } else {
            len = -1;                               /* too long: drop it */
        }
    }
}

/* ---- Hardware --------------------------------------------------------- */

static void uart_init(void)
{
    uart_config_t cfg = {
        .baud_rate = NB_BAUD,
        .data_bits = UART_DATA_8_BITS,
        .parity = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
#if NB_USE_CTS
        .flow_ctrl = UART_HW_FLOWCTRL_CTS,
#else
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
#endif
        .source_clk = UART_SCLK_DEFAULT,
    };
    ESP_ERROR_CHECK(uart_driver_install(NB_UART, 4096, 4096, 0, NULL, 0));
    ESP_ERROR_CHECK(uart_param_config(NB_UART, &cfg));
    ESP_ERROR_CHECK(uart_set_pin(NB_UART, NB_TX_GPIO, NB_RX_GPIO, UART_PIN_NO_CHANGE,
#if NB_USE_CTS
                                 NB_CTS_GPIO
#else
                                 UART_PIN_NO_CHANGE
#endif
                                 ));
}

static void net_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data)
{
    if (base == ETH_EVENT && id == ETHERNET_EVENT_CONNECTED) {
        ESP_LOGI(TAG, "Ethernet link up");
        xEventGroupSetBits(net_ev, EV_LINK_UP);
        show_network();
    } else if (base == ETH_EVENT && id == ETHERNET_EVENT_DISCONNECTED) {
        ESP_LOGW(TAG, "Ethernet link down");
        xEventGroupClearBits(net_ev, EV_LINK_UP | EV_GOT_IP);
        show_network();
    } else if (base == IP_EVENT && id == IP_EVENT_ETH_GOT_IP) {
        ip_event_got_ip_t *e = data;
        ESP_LOGI(TAG, "Ethernet IP " IPSTR, IP2STR(&e->ip_info.ip));
        xEventGroupSetBits(net_ev, EV_GOT_IP);
        show_network();
    } else if (base == IP_EVENT && id == IP_EVENT_ETH_LOST_IP) {
        xEventGroupClearBits(net_ev, EV_GOT_IP);
        show_network();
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

    ESP_ERROR_CHECK(esp_event_handler_register(ETH_EVENT, ESP_EVENT_ANY_ID, net_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_GOT_IP, net_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(IP_EVENT, IP_EVENT_ETH_LOST_IP, net_event_handler, NULL));
    ESP_ERROR_CHECK(esp_eth_start(eth));
}

void app_main(void)
{
    net_ev = xEventGroupCreate();

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());

    if (oled_status_init(OLED_SDA_GPIO, OLED_SCL_GPIO) == ESP_OK) {
        oled_status_line(L_TITLE, "netbridge %s", FW_VERSION);
        oled_status_inverse(L_TITLE, true);
        oled_status_line(L_ETH, "Ethernet down");
        oled_status_line(L_REQ, "Last request:");
        oled_status_line(L_WHAT, "none");
    }

    eth_init();
    uart_init();

    /* TLS handshakes need a good few KB of stack */
    xTaskCreate(request_task, "nb_req", 10240, NULL, 5, NULL);
    ESP_LOGI(TAG, "netbridge %s listening on UART%d @ %d", FW_VERSION, NB_UART, NB_BAUD);
}
