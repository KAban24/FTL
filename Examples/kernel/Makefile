# External kernel module build for the C++ FTL demo.
# Build: make -C /lib/modules/$(uname -r)/build M=$PWD modules
# Or simply: make

ifneq ($(KERNELRELEASE),)

obj-m := ftl_kernel_demo.o

CXX ?= g++
FTL_KERNEL_CXXFLAGS := \
	-std=c++20 -O2 -DNDEBUG -ffreestanding \
	-fno-exceptions -fno-rtti -fno-threadsafe-statics -fno-use-cxa-atexit \
	-fno-stack-protector -fno-asynchronous-unwind-tables -fno-unwind-tables \
	-fno-tree-vectorize -fno-strict-aliasing -fno-pic -fno-PIE \
	-mcmodel=kernel -mno-red-zone -mno-sse -mno-sse2 -mno-mmx \
	-mno-avx -mno-avx2 -mno-80387 -mno-fp-ret-in-387 \
	-mindirect-branch=thunk-extern -mindirect-branch-register \
	-mfunction-return=thunk-extern -fcf-protection=branch -mharden-sls=all \
	-Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wshadow -Werror \
	-I$(src)/../..

$(obj)/ftl_kernel_demo.o: $(src)/ftl_kernel_demo.cpp \
		$(src)/../../algorithms.hpp $(src)/../../entry.hpp FORCE
	$(CXX) $(FTL_KERNEL_CXXFLAGS) -c $< -o $@

else

KDIR ?= /lib/modules/$(shell uname -r)/build
MODULE_DIR := $(CURDIR)

.PHONY: all modules clean

all modules:
	$(MAKE) -C $(KDIR) M=$(MODULE_DIR) modules

clean:
	$(MAKE) -C $(KDIR) M=$(MODULE_DIR) clean

endif
