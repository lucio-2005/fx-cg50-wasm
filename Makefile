# Name of the module, used in Python as "import wasm"
MOD = wasm

# Source files
SRC = module.c src/libc.c $(wildcard src/wasm3/*.c)

# Version of PythonExtra+ to build for. The module works with this version and
# later ones.
PYTHONEXTRA = v1.0.0

#---

ARCH = sh4eb
MPY_DIR = .pythonextra/$(PYTHONEXTRA)
.DEFAULT_GOAL = all

# Use PythonExtra+'s fast double-precision routines instead of libgcc's. The
# latter are kept with other names, for special cases.
FP = build/fastfp
SRC_O = $(FP)/fastfp.o $(FP)/slow_adddf3.o $(FP)/slow_muldf3.o $(FP)/slow_divdf3.o
LIBGCC := $(shell sh-elf-gcc -m4-nofpu -mb -print-libgcc-file-name)
override LIBGCC_PATH = $(FP)/libgcc.a

# Make mpy_ld.py always give the same result
export PYTHONHASHSEED = 0

include $(MPY_DIR)/py/dynruntime.mk

# Download PythonExtra+ the first time, for its headers and tools
$(MPY_DIR)/py/dynruntime.mk:
	rm -rf $(MPY_DIR)
	git -c advice.detachedHead=false clone -q --depth 1 --branch $(PYTHONEXTRA) \
	  https://github.com/lucio-2005/PythonExtra-Plus $(MPY_DIR)

$(FP)/fastfp.o: $(MPY_DIR)/ports/sh/fastfp/fastfp.c
	$(ECHO) "CC $<"
	$(Q)mkdir -p $(FP)
	$(Q)$(CROSS)gcc $(CFLAGS_ARCH) -std=gnu11 -O2 -w -c $< -o $@
$(FP)/slow_%.o:
	$(Q)mkdir -p $(FP)
	$(Q)$(CROSS)ar p $(LIBGCC) $*.o > $@.tmp
	$(Q)$(CROSS)objcopy --redefine-sym ___$*=_slow_$* $@.tmp $@
$(FP)/libgcc.a:
	$(Q)mkdir -p $(FP)
	$(Q)cp $(LIBGCC) $@
	$(Q)$(CROSS)ar d $@ $(addsuffix .o,adddf3 subdf3 muldf3 divdf3 eqdf2 \
	  gedf2 ledf2 floatsidf)
build/$(MOD).native.mpy: | $(FP)/libgcc.a build/tailcalls

build/module.o: CFLAGS += -std=gnu11 -O2
build/src/libc.o: CFLAGS += -w -fno-builtin -fno-tree-loop-distribute-patterns
build/src/wasm3/%.o: CFLAGS += -std=gnu11 -w -DWASM3_SOURCE \
  -include src/wasm3_port.h
# This contains the interpreter, for which -O2 is much faster than -Os
build/src/wasm3/m3_compile.o: CFLAGS += -O2

# Each operation of the interpreter has to end with a jump to the next one. If
# the compiler used a call instead, programs would overflow the stack.
build/tailcalls: build/src/wasm3/m3_compile.o
	$(ECHO) "CHECK $<"
	$(Q)$(CROSS)objdump -d $< | awk ' \
	  /^[0-9a-f]+ <_op_/ { f = $$2; ops++; jump[f] = 0 } \
	  /^$$/ { f = "" } \
	  f && /jmp\t@r/ { jump[f] = 1 } \
	  END { \
	    for(f in jump) \
	      if(!jump[f] && f !~ /^<_op_(ContinueLoop|Loop|CallRawFunction|Unreachable|Return)/) \
	        { print "error: no tail call in " f; bad = 1 } \
	    if(ops < 100) { print "error: operations not found"; bad = 1 } \
	    exit bad }'
	$(Q)touch $@
