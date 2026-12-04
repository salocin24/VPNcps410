ROOT := ..
CC ?= gcc
PKG_CONFIG ?= pkg-config
TARGET := vpncps410-gui
SRC := main.c

GTK_CFLAGS := $(shell $(PKG_CONFIG) --cflags gtk4 2>/dev/null)
GTK_LIBS := $(shell $(PKG_CONFIG) --libs gtk4 2>/dev/null)

CFLAGS ?= -Wall -Wextra -std=c11 -O2
CPPFLAGS += $(GTK_CFLAGS) -I$(ROOT)
LDFLAGS += -L$(ROOT) -Wl,-rpath,'$$ORIGIN/..'
LDLIBS += -lvpn $(GTK_LIBS) -pthread

.PHONY: all clean check-deps

all: check-deps $(ROOT)/libvpn.so $(TARGET)

check-deps:
	@command -v $(PKG_CONFIG) >/dev/null 2>&1 || { echo "Error: pkg-config is required."; exit 1; }
	@$(PKG_CONFIG) --exists gtk4 || { echo "Error: GTK 4 development files were not found. Install the GTK 4 development package and try again."; exit 1; }

$(ROOT)/libvpn.so:
	$(MAKE) -C $(ROOT) libvpn.so

$(TARGET): $(SRC) $(ROOT)/vpn.h $(ROOT)/libvpn.so
	$(CC) $(CFLAGS) $(CPPFLAGS) -o $@ $(SRC) $(LDFLAGS) $(LDLIBS)

clean:
	rm -f $(TARGET)
