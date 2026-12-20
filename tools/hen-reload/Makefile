# SPDX-License-Identifier: ISC
#
# hen-reload: a small program for hbmenu that asks kaiHEN to reload itself.
#   make            out/hen-reload.nro (needs devkitPro with libounce)
#   make clean

ifeq ($(strip $(DEVKITPRO)),)
$(error "Please set DEVKITPRO in your environment. export DEVKITPRO=<path to>/devkitpro")
endif
include $(DEVKITPRO)/libounce/switch2_rules

TARGET   := hen-reload
VERSION  := 1.0.0
OUT      := out
ARCH     := $(SWITCH2_CPU) -mtp=soft -fPIE
INCLUDES := -I$(LIBNX)/include -I../../libkaihen/include
CFLAGS   := -g -O2 -Wall -Wextra -ffunction-sections $(ARCH) -D__SWITCH__ -D__SWITCH2__ $(INCLUDES) -std=gnu11
LDFLAGS  := -specs=$(LIBNX)/switch.specs -g $(ARCH)
TOOLS    := $(DEVKITPRO)/tools/bin

all: $(OUT)/$(TARGET).nro

$(OUT):
	mkdir -p $@

$(OUT)/main.o: main.c | $(OUT)
	$(CC) $(CFLAGS) -c $< -o $@

$(OUT)/$(TARGET).elf: $(OUT)/main.o
	$(CC) $(LDFLAGS) $^ -L$(LIBNX)/lib -lnx -o $@

$(OUT)/$(TARGET).nacp: Makefile | $(OUT)
	$(TOOLS)/nacptool --create "hen-reload" "Olmectron" "$(VERSION)" $@

$(OUT)/$(TARGET).nro: $(OUT)/$(TARGET).elf $(OUT)/$(TARGET).nacp
	$(TOOLS)/elf2nro $< $@ --nacp=$(OUT)/$(TARGET).nacp

clean:
	rm -rf $(OUT)

.PHONY: all clean
