PS5_PAYLOAD_SDK ?= /opt/ps5-payload-sdk
CC := $(PS5_PAYLOAD_SDK)/bin/prospero-clang
CFLAGS := -Wall -Wextra -Werror -O2 -Iconfig
ifdef DDD_RVA_1423
CFLAGS += -DDDD_RVA_1423=$(DDD_RVA_1423)
endif
TARGET := DDD_v0.1.20.elf
SRC := src/main.c
all: $(TARGET)
$(TARGET): $(SRC) config/target.h 14.23.patch
	-@git apply --check 14.23.patch 2>/dev/null && git apply 14.23.patch || true
	$(CC) $(CFLAGS) -o $@ $(SRC)
clean:
	rm -f $(TARGET) src/*.o
.PHONY: all clean
