# Shortcuts for the PlatformIO environments and the tools in tools/. Run `make` for the list.
# Renders go to renders/ (git-ignored); nothing here deletes them.

SCENARIOS_DIR := tools/render/examples
SCENARIOS := $(basename $(notdir $(wildcard $(SCENARIOS_DIR)/*.scenario)))
RENDER := .pio/build/render/program
RUNS ?= 3

.DEFAULT_GOAL := help
.PHONY: help build box box-quiet pot-check upload-pot-check upload-codec-check codec-check device-bench monitor test test-pending check bench \
        render-tool renders render candidates clean

help: ## List the targets
	@grep -E '^[a-z-]+:.*## ' $(MAKEFILE_LIST) | awk -F':.*## ' '{printf "  %-18s %s\n", $$1, $$2}'
	@echo "  Scenarios: $(SCENARIOS)"

# ---- Build

build: ## Build the device firmware (esp32dev)
	pio run -e esp32dev

box: ## Build and upload the box firmware (esp32dev)
	pio run -e esp32dev -t upload

pot-check: ## Build the potentiometer check firmware
	pio run -e pot_check

box-quiet: ## Build and upload the box firmware with no serial output
	pio run -e esp32dev_quiet -t upload

device-bench: ## Build and upload the on-device CPU bench
	pio run -e device_bench -t upload

upload-pot-check: ## Build and upload the potentiometer check to the board
	pio run -e pot_check -t upload

upload-codec-check: ## Build and upload the codec path check to the board
	pio run -e codec_check -t upload

codec-check: ## Measure the codec path through a USB mixer (tools/codec_check.py --help)
	python3 tools/codec_check.py

monitor: ## Open the serial monitor (115200 baud)
	pio device monitor -b 115200

# ---- Tests

test: ## Native tests only, short summary (tools/check.sh --native)
	tools/check.sh --native

test-pending: ## Tests marked FX_PENDING_UNTIL (they fail until their task is done)
	pio test -e pending -f test_panel

check: ## All tests and every build, short summary (tools/check.sh)
	tools/check.sh

bench: ## Host performance check, RUNS=3 by default
	tools/bench.sh --runs $(RUNS)

# ---- Listening renders

render-tool:
	pio run -e render -s

renders: render-tool ## Render every example scenario to renders/<name>.wav and .svg
	@mkdir -p renders
	@for s in $(SCENARIOS); do \
		$(RENDER) $(SCENARIOS_DIR)/$$s.scenario --wav renders/$$s.wav --svg renders/$$s.svg || exit 1; \
	done

render: render-tool ## Render one scenario: make render SCENARIO=count-box [TARGET=box-plain]
	@test -n "$(SCENARIO)" || { echo "usage: make render SCENARIO=<name> [TARGET=<target>]"; exit 2; }
	@mkdir -p renders
	$(RENDER) $(SCENARIOS_DIR)/$(SCENARIO).scenario $(if $(TARGET),--target $(TARGET)) \
		--wav renders/$(SCENARIO)$(if $(TARGET),-$(TARGET)).wav --svg renders/$(SCENARIO)$(if $(TARGET),-$(TARGET)).svg

candidates: ## Render one scenario through box and box-plain: make candidates SCENARIO=tape-character-count
	@test -n "$(SCENARIO)" || { echo "usage: make candidates SCENARIO=<name>"; exit 2; }
	tools/render-candidates.sh $(SCENARIOS_DIR)/$(SCENARIO).scenario

# ---- Cleaning

clean: ## Remove the build output (.pio/build); renders/ stays
	rm -rf .pio/build
