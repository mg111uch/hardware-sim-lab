# Open Hardware Laboratory (OHL) — dependency-free C11 build
CC      ?= gcc
EMCC    ?= emcc
CFLAGS  ?= -std=c11 -Wall -Wextra -Werror -pedantic -O2 -g
CPPFLAGS := -Icore -Ilogic -Imemory -Iinterconnect -Icpu -Inpu -Igpu -Ifpga -Itsu -Iquantum -Illm -Iwasm -Idemos -Ibenchmarks
LDFLAGS ?=
EMFLAGS ?= -std=c11 -Wall -Wextra -Werror -O2 -s MODULARIZE=1 -s EXPORT_NAME=createOHLModule \
           -s ALLOW_MEMORY_GROWTH=1 -s FORCE_FILESYSTEM=1 \
           -s EXPORTED_RUNTIME_METHODS=cwrap,UTF8ToString,stringToUTF8,lengthBytesUTF8,HEAPU8,getValue,setValue,FS \
           -s EXPORTED_FUNCTIONS=_malloc,_free

PIE_FRONTEND ?= $(HOME)/Hello/Agentic_Unit_PIE/codebase/frontend
WEB_FILES  := index.html style.css README.md api.js model.js netlist.js fpga_panel.js tsu_panel.js fabric_panel.js qpu_panel.js editor.js \
              dashboard.js terminal.js memoryview.js main.js ohl.js ohl.wasm os_disk.js

BUILD      := build
LIB_SRCS   := $(wildcard core/*.c) $(wildcard logic/*.c) \
              $(wildcard memory/*.c) $(wildcard interconnect/*.c) \
              $(wildcard cpu/*.c) $(wildcard npu/*.c) $(wildcard gpu/*.c) \
              $(wildcard fpga/*.c) $(wildcard tsu/*.c) $(wildcard quantum/*.c) $(wildcard llm/*.c) $(wildcard demos/*.c) wasm/ohl_api.c
LIB_OBJS   := $(patsubst %.c,$(BUILD)/%.o,$(LIB_SRCS))
TEST_SRCS  := $(wildcard tests/test_*.c) tests/main.c
DEMO_SRCS  := $(wildcard experiments/*.c)

.PHONY: all test check wasm sync-pie clean fpga-check vse-calibrate web-netlists

all: $(BUILD)/ohl_tests $(patsubst experiments/%.c,$(BUILD)/%,$(DEMO_SRCS))

$(BUILD)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/ohl_tests: $(TEST_SRCS) $(LIB_OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(TEST_SRCS) $(LIB_OBJS) -o $@ $(LDFLAGS)

$(BUILD)/%: experiments/%.c $(LIB_OBJS)
	@mkdir -p $(dir $@)
	$(CC) $(CPPFLAGS) $(CFLAGS) $< $(LIB_OBJS) -o $@ $(LDFLAGS)

test: $(BUILD)/ohl_tests
	@$(BUILD)/ohl_tests

check: all test
	@$(BUILD)/m1_demo | diff -u tests/golden/m1_demo.txt -
	@echo "golden trace: OK"
	@$(BUILD)/tiny_transformer_ref --json | diff -u tests/golden/tiny_transformer.json -
	@echo "tiny transformer golden: OK"

web/os_disk.js: basics-OS/disk.img scripts/gen_derived.py
	@python3 scripts/gen_derived.py

wasm: web/ohl.js web/os_disk.js

web/ohl.js: Makefile $(LIB_SRCS) $(wildcard core/*.h) $(wildcard logic/*.h) $(wildcard memory/*.h) $(wildcard interconnect/*.h) $(wildcard cpu/*.h) $(wildcard npu/*.h) $(wildcard gpu/*.h) $(wildcard fpga/*.h) $(wildcard tsu/*.h) $(wildcard quantum/*.h) $(wildcard llm/*.h) $(wildcard demos/*.h) wasm/ohl_api.h
	$(EMCC) $(CPPFLAGS) $(EMFLAGS) $(LIB_SRCS) -o $@

web-netlists:
	python3 fpga/export_web_netlists.py

sync-pie: wasm web-netlists
	@mkdir -p $(PIE_FRONTEND)/ohl/netlists
	@cp $(addprefix web/,$(WEB_FILES)) $(PIE_FRONTEND)/ohl/
	@cp web/netlists/*.net $(PIE_FRONTEND)/ohl/netlists/
	@echo "synced OHL web app -> $(PIE_FRONTEND)/ohl"

fpga-check: $(BUILD)/fpga_netlist_sim
	python3 fpga/vse_crosscheck.py

vse-calibrate: fpga-check
	python3 fpga/vse_calibration.py

clean:
	rm -rf $(BUILD) web/ohl.js web/ohl.wasm
