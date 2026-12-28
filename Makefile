# ZeroVault build. Targets: test, firmware, check, clean.
SHELL    := /bin/bash
SRC      := firmware/zerovault/src
BUILD    := build
PORTABLE := $(wildcard $(SRC)/crypto/*.cpp $(SRC)/vault/*.cpp $(SRC)/entropy/*.cpp \
              $(SRC)/storage/*.cpp $(SRC)/terminal/*.cpp $(SRC)/commands/*.cpp \
              $(SRC)/led/*.cpp $(SRC)/wordlist/*.cpp)
TESTS    := $(wildcard tests/*.cpp)

SANITIZE := -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer
WARN     := -Wall -Wextra -Wpedantic -Wshadow -Wconversion -Wold-style-cast -Werror
CXXFLAGS := -std=c++20 -O1 -g $(SANITIZE) $(WARN)
# Test code uses casual integer conversions; the firmware sources may not.
TESTFLAGS := -std=c++20 -O1 -g $(SANITIZE) -Wall -Wextra -Werror

OBJS := $(PORTABLE:%.cpp=$(BUILD)/native/%.o) $(TESTS:%.cpp=$(BUILD)/native/%.o) \
        $(BUILD)/native/monocypher.o

.PHONY: test firmware check clean
test: $(BUILD)/native/run-tests
	$(BUILD)/native/run-tests $(ONLY)

$(BUILD)/native/run-tests: $(OBJS)
	$(CXX) $(SANITIZE) -o $@ $(OBJS)

$(BUILD)/native/$(SRC)/%.o: $(SRC)/%.cpp
	@mkdir -p $(@D)
	$(CXX) $(CXXFLAGS) -MMD -c -o $@ $<

$(BUILD)/native/tests/%.o: tests/%.cpp
	@mkdir -p $(@D)
	$(CXX) $(TESTFLAGS) -MMD -c -o $@ $<

$(BUILD)/native/monocypher.o: $(SRC)/third_party/monocypher/monocypher.c
	@mkdir -p $(@D)
	$(CC) -std=c99 -O2 -g $(SANITIZE) -Wall -Wextra -c -o $@ $<

# Options are spelled out because the board's defaults have no filesystem region.
# --wrap: see src/hal/usb_scrub.cpp and the end of src/hal/device.cpp.
OPT      ?= Optimize2
FQBN     := rp2040:rp2040:waveshare_rp2040_zero:flash=2097152_131072,freq=200,opt=$(OPT),usbstack=picosdk
WRAPS    := -Wl,--wrap=rom_reset_usb_boot -Wl,--wrap=rom_reset_usb_boot_extra \
            -Wl,--wrap=tu_fifo_config -Wl,--wrap=usbd_edpt_xfer
FW       := $(BUILD)/firmware

firmware:
	@rm -rf $(FW)/sketch  # arduino-cli keeps copies of deleted files
	@mkdir -p $(FW)
	arduino-cli compile --fqbn "$(FQBN)" --warnings all \
	  --build-property "compiler.c.elf.extra_flags=$(WRAPS)" \
	  --build-path $(abspath $(FW)) firmware/zerovault 2>&1 | tee $(FW)/build.log; \
	  test $${PIPESTATUS[0]} -eq 0
	@if grep -E 'zerovault/(src|zerovault).*warning:' $(FW)/build.log | grep -v third_party; then \
	  echo "Warnings in project code"; exit 1; fi
	python3 -I tools/check_layout.py $(FW)
	@mkdir -p dist && cp $(FW)/zerovault.ino.uf2 dist/zerovault.uf2 && ls -l dist

check:
	python3 -I tools/check_layout.py $(FW)

clean:
	rm -rf $(BUILD)

-include $(OBJS:.o=.d)
