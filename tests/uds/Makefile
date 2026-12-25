ifeq ($(strip $(DEVKITARM)),)
$(error "Please set DEVKITARM in your environment.")
endif

include $(DEVKITARM)/3ds_rules

TARGET   := uds_test
BUILD    := build
ARCH     := -march=armv6k -mtune=mpcore -mfloat-abi=hard -mtp=soft
CFLAGS   := -g -Wall -Wextra -O2 -mword-relocations -ffunction-sections -fno-short-enums \
            -Werror=frame-larger-than=8192 -D__3DS__ $(ARCH) \
            -I$(CURDIR)/../../3ds_port/source -I$(CTRULIB)/include
LDFLAGS  := -specs=3dsx.specs -g $(ARCH) -Wl,-Map,$(BUILD)/$(TARGET).map
LIBS     := -L$(CTRULIB)/lib -lctru -lm

SRCS := \
	$(CURDIR)/source/main.c \
	$(CURDIR)/../../3ds_port/source/net_link.c \
	$(CURDIR)/../../3ds_port/source/net_dgram.c \
	$(CURDIR)/../../3ds_port/source/net_uds.c

OBJS := \
	$(BUILD)/main.o \
	$(BUILD)/net_link.o \
	$(BUILD)/net_dgram.o \
	$(BUILD)/net_uds.o

.PHONY: all clean

all: $(BUILD) $(TARGET).3dsx

$(BUILD):
	@mkdir -p $(BUILD)

$(BUILD)/main.o: $(CURDIR)/source/main.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/net_link.o: $(CURDIR)/../../3ds_port/source/net_link.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/net_dgram.o: $(CURDIR)/../../3ds_port/source/net_dgram.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/net_uds.o: $(CURDIR)/../../3ds_port/source/net_uds.c | $(BUILD)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/$(TARGET).elf: $(OBJS)
	$(CC) $(LDFLAGS) $(OBJS) $(LIBS) -o $@

$(TARGET).3dsx: $(BUILD)/$(TARGET).elf
	3dsxtool $< $@

clean:
	rm -rf $(BUILD) $(TARGET).3dsx
