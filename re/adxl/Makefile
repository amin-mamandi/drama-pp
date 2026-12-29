# Build the adxl_xlate kernel module and the bandwidth test.
#
#   make            build build/adxl_xlate.ko
#   make load       build and insert the module (uses sudo)
#   make unload     remove the module (uses sudo)
#   make pair_bw    build build/pair_bw, the bandwidth test (optional)
#   make wpq_depth  build build/wpq_depth, the write queue depth test (optional)
#   make wpq_watermark  build the write queue watermark test (optional)
#
# All output goes to build/. Delete that directory to start over.
#
# Override for another kernel or compiler:
#   make KDIR=/path/to/kernel/build KCC=gcc-12

KDIR  ?= /lib/modules/$(shell uname -r)/build
BUILD := $(CURDIR)/build

# Use the compiler that built the kernel, when it is installed.
KCC ?= $(shell cc=$$(sed -n 's/^CONFIG_CC_VERSION_TEXT="\([^ "]*\).*/\1/p' $(KDIR)/.config 2>/dev/null); \
	command -v "$$cc" 2>/dev/null || echo gcc)

all: module

# The kernel build writes next to the source, so build a copy.
module:
	@mkdir -p $(BUILD)
	@cp -p adxl_xlate.c $(BUILD)/
	@echo 'obj-m := adxl_xlate.o' > $(BUILD)/Makefile
	$(MAKE) -C $(KDIR) M=$(BUILD) CC=$(KCC) modules

load: module
	sudo insmod $(BUILD)/adxl_xlate.ko

unload:
	sudo rmmod adxl_xlate

pair_bw: $(BUILD)/pair_bw

$(BUILD)/pair_bw: pair_bw.cpp ../bank_mapping.h
	@mkdir -p $(BUILD)
	$(CXX) -O3 -std=c++17 -Wall -I.. $< -o $@

wpq_depth wpq_watermark: %: $(BUILD)/%

$(BUILD)/wpq_%: wpq_%.cpp wpq_common.h
	@mkdir -p $(BUILD)
	$(CXX) -O2 -std=c++17 -Wall -pthread $< -o $@

.PHONY: all module load unload pair_bw wpq_depth wpq_watermark
