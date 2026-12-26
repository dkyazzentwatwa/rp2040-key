# ZeroVault build. Targets: test, firmware, check, size, clean.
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

.PHONY: test firmware check size clean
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

clean:
	rm -rf $(BUILD)

-include $(OBJS:.o=.d)
