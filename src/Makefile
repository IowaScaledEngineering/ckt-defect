#*************************************************************************
#Title:    
#Authors:  Michael Petersen
#          
#File:     
#
#*************************************************************************

export GIT_DISCOVERY_ACROSS_FILESYSTEM := 1

BASE_NAME = ckt-defect

ARD_ESP32_VER = 3.3.12

GITREV := $(shell GIT_DISCOVERY_ACROSS_FILESYSTEM=1 git rev-parse --short=6 HEAD 2>/dev/null || echo "unknown")
REV    := $(shell GIT_DISCOVERY_ACROSS_FILESYSTEM=1 ./git-revision.sh 2>/dev/null || echo "v0.0.0")

#BOARD     = esp32:esp32:esp32s2:CDCOnBoot=cdc,UploadMode=cdc,PSRAM=enabled,PartitionScheme=huge_app
BOARD     = esp32:esp32:esp32s2:CDCOnBoot=cdc,UploadMode=cdc,PSRAM=enabled
OPTIONS   = --build-property upload.maximum_size=4128768 \
            --build-property compiler.cpp.extra_flags='-DGIT_REV="$(GITREV)" -DVERSION_STRING="$(REV)" -DWRAP_TINYUSB_STRING_DESC' \
            --build-property compiler.c.elf.extra_flags='-Wl,--wrap=tinyusb_add_string_descriptor' \
            --build-property compiler.optimization_flags=-O2 \
            --libraries ckt-defect/menu/
PORT     ?= /dev/ttyACM0

ARDUINO   = arduino-cli
BUILD_DIR = ./build
RELEASE_DIR = ./release
RELEASE_BIN = $(RELEASE_DIR)/$(BASE_NAME)-$(REV)-$(GITREV).bin

COMPILE   = $(ARDUINO) compile -b $(BOARD) --build-path $(BUILD_DIR) $(OPTIONS) $(BASE_NAME) --warnings all

define ESP_TOUCH_RESET
	@echo "Putting ESP32-S2 into bootloader mode..."
	@python3 -c "import serial; s = serial.Serial('$(PORT)', 1200); s.close()"
	@bash -c 'sleep 0.2'
	@echo "Waiting for port $(PORT) to reappear..."
	@bash -c 'for i in {1..10}; do [ -e $(PORT) ] && exit 0; sleep 0.3; done; echo "Port $(PORT) did not reappear!"; exit 1'
	@bash -c 'sleep 0.5; echo "Done!"'
endef

.PHONY: help check-version generate-codec compile compile-clean compile-verbose upload upload-fresh flash terminal check-clean release-build

help:
	@echo "make compile........ Build $(BASE_NAME) (runs generate-codec first)"
	@echo "make compile-clean.. Clean build $(BASE_NAME) (rebuilds core/build_opt.h)"
	@echo "make generate-codec. Run config generator & NVM coverage verifier"
	@echo "make upload......... Flash the application firmware"
	@echo "make upload-fresh... Flash all the firmware"
	@echo "make release-build.. Clean build and package merged release binary"
	@echo "make flash.......... Flash merged .bin file, provide file as BIN variable"
	@echo "make terminal....... Open uart terminal"

# https://arduino.github.io/arduino-cli/0.32/commands/arduino-cli_compile/

check-version:
	@INSTALLED_VER=$$($(ARDUINO) core list 2>/dev/null | awk '$$1=="esp32:esp32" {print $$2}'); \
	if [ -z "$$INSTALLED_VER" ]; then \
		echo "Error: ESP32 core (esp32:esp32) is not installed!"; \
		echo "Run: $(ARDUINO) core install esp32:esp32@$(ARD_ESP32_VER)"; \
		exit 1; \
	elif [ "$$INSTALLED_VER" != "$(ARD_ESP32_VER)" ]; then \
		echo "Error: ESP32 core version mismatch!"; \
		echo "  Required: $(ARD_ESP32_VER)"; \
		echo "  Found:    $$INSTALLED_VER"; \
		echo "Run: $(ARDUINO) core install esp32:esp32@$(ARD_ESP32_VER)"; \
		exit 1; \
	fi

generate-codec:
	@python3 tools/gen_codec.py

compile: check-version generate-codec
	$(COMPILE)

compile-clean: check-version generate-codec
	$(COMPILE) --clean

compile-verbose: check-version generate-codec
	$(COMPILE) -v

# Routine upload: Only flashes the sketch binary (preserves preferences/NVS)
upload:
	$(ESP_TOUCH_RESET)
	esptool --chip esp32s2 --port $(PORT) --baud 921600 --before default-reset --after hard-reset write-flash \
		0x10000 $(BUILD_DIR)/$(BASE_NAME).ino.bin

# Fresh board upload: Flashes bootloader, partition table, boot app, and sketch
upload-fresh:
	$(ESP_TOUCH_RESET)
	esptool --chip esp32s2 --port $(PORT) --baud 921600 --before default-reset --after hard-reset write-flash \
		0x1000 $(BUILD_DIR)/$(BASE_NAME).ino.bootloader.bin \
		0x8000 $(BUILD_DIR)/$(BASE_NAME).ino.partitions.bin \
		0xe000 $(BUILD_DIR)/boot_app0.bin \
		0x10000 $(BUILD_DIR)/$(BASE_NAME).ino.bin

check-clean:
	@if [ -n "$$(git status --porcelain .)" ]; then \
		echo "Error: uncommitted or untracked changes exist in src/. Commit or clean them before running release-build:"; \
		git status --short .; \
		exit 1; \
	fi

release-build: check-version check-clean
	$(COMPILE) --clean
	mkdir -p $(RELEASE_DIR)
	cp $(BUILD_DIR)/$(BASE_NAME).ino.merged.bin $(RELEASE_BIN)
	@echo "Release binary created: $(RELEASE_BIN) (version $(REV), git $(GITREV))"

flash:
	$(ESP_TOUCH_RESET)
	esptool --chip esp32s2 --port $(PORT) --baud 921600 --before default-reset --after hard-reset write-flash 0x0 $(BIN)

terminal:
	miniterm.py $(PORT) 115200
