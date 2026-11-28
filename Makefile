# Kestrel: a small ARM64 Unix-like kernel for QEMU's "virt" board.
#
#   make            build build/kernel.elf
#   make run        boot it in QEMU (quit: Ctrl-A then X)
#   make test       boot, run the automated test suite, check the output
#   make debug      boot paused, waiting for gdb/lldb on port 1234
#
# Needs clang + ld.lld (LLVM) and qemu-system-aarch64.
# macOS: brew install llvm lld qemu   (Makefile finds Homebrew's llvm itself)

# Prefer Homebrew LLVM on macOS: Apple's clang lacks some ELF bits we rely on.
BREW_LLVM := $(shell brew --prefix llvm 2>/dev/null)
ifneq ($(wildcard $(BREW_LLVM)/bin/clang),)
  CLANG ?= $(BREW_LLVM)/bin/clang
else
  CLANG ?= clang
endif
LD    ?= ld.lld
QEMU  ?= qemu-system-aarch64
CPUS  ?= 4

# Make's built-in LD default is "ld"; we always want lld.
ifeq ($(origin LD),default)
  LD := ld.lld
endif

B := build

COMMON  := --target=aarch64-none-elf -mcpu=cortex-a72 -O2 -g -std=gnu11 \
           -Wall -Wextra -Werror -Wno-unused-parameter \
           -ffreestanding -fno-builtin -nostdlib -nostdinc \
           -fno-stack-protector -fno-pic -fno-omit-frame-pointer \
           -mgeneral-regs-only -mstrict-align
KCFLAGS := $(COMMON) -Ikernel
UCFLAGS := $(COMMON) -Ikernel -Iuser -Wno-infinite-recursion

KSRCS := $(wildcard kernel/*.c)
KASMS := $(wildcard kernel/*.S)
KOBJS := $(patsubst kernel/%,$(B)/kernel/%.o,$(KSRCS) $(KASMS)) $(B)/kernel/programs.S.o

# User programs: every user/<name>.c that defines main() becomes "name".
ULIB   := $(B)/user/crt0.S.o $(B)/user/usys.S.o $(B)/user/ulib.c.o $(B)/user/fmt.c.o
UPROGS := $(filter-out ulib,$(basename $(notdir $(wildcard user/*.c))))
UBINS  := $(addprefix $(B)/user/_,$(UPROGS))

all: $(B)/kernel.elf

$(B)/kernel.elf: $(KOBJS) kernel/kernel.ld
	$(LD) -T kernel/kernel.ld -o $@ $(KOBJS)
	@echo "  built $@ ($(words $(UPROGS)) user programs: $(UPROGS))"

$(B)/kernel/%.c.o: kernel/%.c $(wildcard kernel/*.h) | $(B)/kernel
	$(CLANG) $(KCFLAGS) -c $< -o $@

$(B)/kernel/%.S.o: kernel/%.S kernel/param.h | $(B)/kernel
	$(CLANG) $(KCFLAGS) -c $< -o $@

# Embed every user binary in the kernel image, plus a name -> bytes table.
$(B)/kernel/programs.S: $(UBINS) | $(B)/kernel
	@sh scripts/gen_programs.sh $(UPROGS) > $@

$(B)/kernel/programs.S.o: $(B)/kernel/programs.S $(UBINS)
	$(CLANG) $(KCFLAGS) -c $< -o $@

$(B)/user/%.c.o: user/%.c $(wildcard user/*.h) kernel/syscall.h | $(B)/user
	$(CLANG) $(UCFLAGS) -c $< -o $@

$(B)/user/fmt.c.o: kernel/fmt.c kernel/fmt.h | $(B)/user
	$(CLANG) $(UCFLAGS) -c $< -o $@

$(B)/user/%.S.o: user/%.S kernel/syscall.h | $(B)/user
	$(CLANG) $(UCFLAGS) -c $< -o $@

$(B)/user/_%: $(B)/user/%.c.o $(ULIB) user/user.ld
	$(LD) -S -z max-page-size=4096 -T user/user.ld -o $@ $(ULIB) $<

$(B)/kernel $(B)/user:
	@mkdir -p $@

QEMUOPTS := -machine virt,gic-version=2 -cpu cortex-a72 -smp $(CPUS) -m 128M \
            -nographic -kernel $(B)/kernel.elf

run: $(B)/kernel.elf
	$(QEMU) $(QEMUOPTS)

debug: $(B)/kernel.elf
	@echo "Attach with: lldb $(B)/kernel.elf -o 'gdb-remote 1234'"
	$(QEMU) $(QEMUOPTS) -S -s

test: $(B)/kernel.elf
	@QEMU="$(QEMU)" QEMUOPTS="$(QEMUOPTS)" bash scripts/run_tests.sh

clean:
	rm -rf $(B)

.PHONY: all run debug test clean
.SECONDARY:
