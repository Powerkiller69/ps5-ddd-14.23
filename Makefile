PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
CC := $(PS5_PAYLOAD_SDK)/bin/prospero-clang
CFLAGS := -Wall -Wextra -Werror -O2 -Iconfig
TARGET := DDD_v0.1.20.elf
SRC := src/main.c
all: $(TARGET)
$(TARGET): $(SRC) config/target.h
	$(CC) $(CFLAGS) -o $@ $(SRC)
clean:
	rm -f $(TARGET) src/*.o
.PHONY: all clean
