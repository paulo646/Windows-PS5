# Makefile - WinLoaderPS5.elf (ps5-payload-sdk)
PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk

# Caminho do toolchain do SDK: confira no samples/hello_world do seu SDK
include $(PS5_PAYLOAD_SDK)/toolchain/prospero.mk

TARGET := WinLoaderPS5.elf
SRCS   := main.c search_download.c vm_manager.c
OBJS   := $(SRCS:.c=.o)

CFLAGS += -std=gnu11 -Wall -Wextra -O2 -DPS5_BUILD
LDLIBS += -lcurl -lpthread

.PHONY: all clean
all: $(TARGET)

%.o: %.c search_download.h vm_manager.h
	$(CC) $(CFLAGS) -c $< -o $@

$(TARGET): $(OBJS)
	$(CC) $(LDFLAGS) -o $@ $(OBJS) $(LDLIBS)

clean:
	rm -f $(OBJS) $(TARGET)
