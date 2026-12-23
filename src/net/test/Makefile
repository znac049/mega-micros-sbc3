# libnet's test, on the host (Linux, gcc): the library, built as for
# Mega-DOS but with net_port_host.c, against a PPP server like the WT32-ETH01
# router's (server.c), over a simulated 115200 baud line (run.py).
#
#   make check              build and run
#   ./run.py --noise 2000   with a corrupted byte in 2000

LWIP_DIR = ../lwip
include ../lwip.mk

CC      = gcc
WARN    = -Wall -Wextra -Werror
CFLAGS  = -std=c11 -g -O1 -DNET_HOST $(WARN)

CLIENT_INC = -I.. -I../port -I$(LWIP_DIR)/src/include
SERVER_INC = -Iserver_port -I../port -I$(LWIP_DIR)/src/include

CLIENT_SRC = ../net.c net_port_host.c client.c $(LWIP_SOURCES)
SERVER_SRC = server.c $(LWIP_SOURCES) $(LWIP_DIR)/src/netif/ppp/upap.c

all: client server

client: $(CLIENT_SRC) ../net.h ../net_port.h ../port/lwipopts.h ../port/arch/cc.h
	$(CC) $(CFLAGS) $(CLIENT_INC) -o $@ $(CLIENT_SRC)

server: $(SERVER_SRC) server_port/lwipopts.h ../port/lwipopts.h ../port/arch/cc.h
	$(CC) $(CFLAGS) $(SERVER_INC) -o $@ $(SERVER_SRC)

# The client with lwIP's counters, printed at the end
client-stats: $(CLIENT_SRC) ../net.h ../net_port.h ../port/lwipopts.h ../port/arch/cc.h
	$(CC) $(CFLAGS) -DNET_TEST_STATS -DLWIP_STATS=1 -DLWIP_STATS_DISPLAY=1 $(CLIENT_INC) -o client $(CLIENT_SRC)

check: all
	./run.py

clean:
	rm -f client server

.PHONY: all check clean client-stats
