# The parts of lwIP (2.2.1, in lwip/) that libnet uses, for this Makefile
# and test/'s

LWIP_DIR ?= lwip

LWIP_INCLUDES = -Iport -I$(LWIP_DIR)/src/include

LWIP_SOURCES = \
	$(addprefix $(LWIP_DIR)/src/core/, def.c dns.c inet_chksum.c init.c ip.c \
		mem.c memp.c netif.c pbuf.c raw.c stats.c sys.c tcp.c tcp_in.c \
		tcp_out.c timeouts.c udp.c) \
	$(addprefix $(LWIP_DIR)/src/core/ipv4/, icmp.c ip4.c ip4_addr.c) \
	$(addprefix $(LWIP_DIR)/src/netif/ppp/, auth.c fsm.c ipcp.c lcp.c magic.c \
		ppp.c pppos.c utils.c)
