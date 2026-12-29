# Build the adxl_xlate kernel module for the running kernel.
#
#   make            build adxl_xlate.ko
#   make load       insert the module (uses sudo)
#   make unload     remove the module (uses sudo)
#   make clean      delete build output
#
# Override for another kernel or compiler:
#   make KDIR=/path/to/kernel/build KCC=gcc-12

ifneq ($(KERNELRELEASE),)

obj-m := adxl_xlate.o

else

KDIR ?= /lib/modules/$(shell uname -r)/build

# Use the compiler that built the kernel, when it is installed.
KCC ?= $(shell cc=$$(sed -n 's/^CONFIG_CC_VERSION_TEXT="\([^ "]*\).*/\1/p' $(KDIR)/.config 2>/dev/null); \
	command -v "$$cc" 2>/dev/null || echo gcc)

all:
	$(MAKE) -C $(KDIR) M=$(CURDIR) CC=$(KCC) modules

load: all
	sudo insmod adxl_xlate.ko

unload:
	sudo rmmod adxl_xlate

clean:
	$(MAKE) -C $(KDIR) M=$(CURDIR) CC=$(KCC) clean

.PHONY: all load unload clean

endif
