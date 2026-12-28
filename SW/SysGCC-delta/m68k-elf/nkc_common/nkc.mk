# Common build rules for NKC / JADOS programs (m68k-elf GCC, Windows and Linux)
#
# Project Makefile:
#   TARGET   = mine                  # -> _out/mine.68k (+ .elf .map .lst .s19)
#   CSRCS    = gp_helper.c
#   CPPSRCS  = mine.cpp board.cpp    # C++ sources: linked with g++, libstdc++ without exceptions
#   ASM_SRCS =                       # GNU as sources (*.s)
#   DEFS     = -DUSE_SURROUND        # optional: additional defines / flags
#   GCCDIR  ?= $(patsubst %/bin/,%,$(dir $(shell which m68k-elf-gcc)))
#   include $(GCCDIR)/nkc_common/nkc.mk
#
# Options (make variable or environment):
#   NKC_CPU=1|2   68008 / 68000 or 68020 (default 2). libnkc.a is built for one setting (install_nkc.sh)!
#   NKC_ARCH=...  CPU flags, default -m68000; 68020 without FPU: NKC_ARCH="-m68020 -msoft-float"
#   NKC_GC=0      no --gc-sections (removal of unused functions / data)
#   PORT, BAUD    for "make load" (dl.py), DL_PY = path to dl.py
#
# Targets: all (default), clean, clean_all, load

NKC_COMMON := $(dir $(lastword $(MAKEFILE_LIST)))
include $(NKC_COMMON)nkc_tools.mk

OUTDIR  ?= ./_out/
OBJPATH  = ./obj
NKC_GC  ?= 1

COMMON_FLAGS = -g -Os $(NKC_ARCH) -Wall -fomit-frame-pointer -fno-stack-protector \
               -Dndrcomp -DUSE_JADOS -Dcpu=$(NKC_CPU) -I$(NKC_COMMON) $(DEFS) $(ISEARCH) -MMD -MP
NKC_CFLAGS   = $(COMMON_FLAGS) -std=gnu99
NKC_CXXFLAGS = $(COMMON_FLAGS) -std=gnu++11 -fno-exceptions

# --wrap: fopen / freopen pass the text / binary mode ("b") to the JADOS file functions (jfile.c)
NKC_LDFLAGS  = -T $(NKC_COMMON)rm_ram1.ld -Wl,-Map,$(OUTDIR)$(TARGET).map -Wl,--wrap=fopen,--wrap=freopen
ifeq ($(NKC_GC),1)
  NKC_LDFLAGS += -Wl,--gc-sections
endif

# -lnkc directly behind the objects, i.e. in front of libstdc++: its throw helpers and
# operator new (nothrow.cpp) replace the libstdc++ ones - no exception handling code
ifneq ($(strip $(CPPSRCS)),)
  NKC_LINK   = $(CXX) $(NKC_CXXFLAGS) -fno-exceptions
  NKC_LDLIBS = -lnkc -lm -lgcc -lstdc++
else
  NKC_LINK   = $(CC) $(NKC_CFLAGS) -nostartfiles   # C: no crtbegin/crtend (as before), crt0 is the startup code
  NKC_LDLIBS = -lnkc -lm -lgcc
endif

OBJCOPY_FLAGS = --only-section=.text --only-section=.rodata \
                --only-section=.vectors --only-section=.data

OBJS  = $(addprefix $(OBJPATH)/, $(addsuffix .o, $(notdir $(basename $(CSRCS) $(CPPSRCS) $(ASM_SRCS)))))
ELF   = $(OUTDIR)$(TARGET).elf

.PHONY: all clean clean_all print_codesize load
all: $(OUTDIR)$(TARGET).68k $(OUTDIR)$(TARGET).s19 $(OUTDIR)$(TARGET).lst print_codesize

# MSYS uses POSIX recipes even though OS is Windows_NT; native make may use cmd.exe.
ifeq ($(OS),Windows_NT)
  ifneq ($(findstring /,$(SHELL)),)
    NKC_MKDIR = mkdir -p "$@"
  else
    NKC_MKDIR = if not exist "$@" mkdir "$@"
  endif
else
  NKC_MKDIR = mkdir -p $@
endif
$(OUTDIR) $(OBJPATH):
	@$(NKC_MKDIR)

# rm_ram1.ld: STARTUP(obj/crt0.o)
$(OBJPATH)/crt0.o: $(NKC_COMMON)crt0.c | $(OBJPATH)
	$(CC) $(NKC_CFLAGS) -c $< -o $@

$(ELF): $(OBJPATH)/crt0.o $(OBJS) | $(OUTDIR)
	$(NKC_LINK) $(NKC_LDFLAGS) -o $@ $(OBJS) $(NKC_LDLIBS)

$(OUTDIR)$(TARGET).68k: $(ELF)
	$(OBJCOPY) --output-target=binary $< $@

$(OUTDIR)$(TARGET).s19: $(ELF)
	$(OBJCOPY) $(OBJCOPY_FLAGS) --output-target=srec $< $@

$(OUTDIR)$(TARGET).lst: $(ELF)
	$(OBJDUMP) -S $< > $@

print_codesize: $(ELF)
	$(SIZE) $<

define NKC_COMPILE
$(OBJPATH)/$(notdir $(basename $(1))).o: $(1) | $(OBJPATH)
	$(2) -c $$< -o $$@
endef
$(foreach s,$(filter %.c,$(CSRCS)),$(eval $(call NKC_COMPILE,$(s),$$(CC) $$(NKC_CFLAGS))))
$(foreach s,$(filter %.cpp %.cc,$(CPPSRCS)),$(eval $(call NKC_COMPILE,$(s),$$(CXX) $$(NKC_CXXFLAGS))))
$(foreach s,$(filter %.s %.S,$(ASM_SRCS)),$(eval $(call NKC_COMPILE,$(s),$$(CC) $$(NKC_CFLAGS))))

-include $(OBJS:.o=.d) $(OBJPATH)/crt0.d

ifeq ($(OS),Windows_NT)
  ifneq ($(findstring /,$(SHELL)),)
clean:
	$(RM) $(OBJPATH)/*.o $(OBJPATH)/*.d $(OUTDIR)$(TARGET).elf $(OUTDIR)$(TARGET).68k \
	      $(OUTDIR)$(TARGET).s19 $(OUTDIR)$(TARGET).lst $(OUTDIR)$(TARGET).map
  else
clean:
	@if exist "$(subst /,\,$(OBJPATH))\*.o" del /Q /F "$(subst /,\,$(OBJPATH))\*.o"
	@if exist "$(subst /,\,$(OBJPATH))\*.d" del /Q /F "$(subst /,\,$(OBJPATH))\*.d"
	@if exist "$(subst /,\,$(OUTDIR))$(TARGET).elf" del /Q /F "$(subst /,\,$(OUTDIR))$(TARGET).elf"
	@if exist "$(subst /,\,$(OUTDIR))$(TARGET).68k" del /Q /F "$(subst /,\,$(OUTDIR))$(TARGET).68k"
	@if exist "$(subst /,\,$(OUTDIR))$(TARGET).s19" del /Q /F "$(subst /,\,$(OUTDIR))$(TARGET).s19"
	@if exist "$(subst /,\,$(OUTDIR))$(TARGET).lst" del /Q /F "$(subst /,\,$(OUTDIR))$(TARGET).lst"
	@if exist "$(subst /,\,$(OUTDIR))$(TARGET).map" del /Q /F "$(subst /,\,$(OUTDIR))$(TARGET).map"
  endif
else
clean:
	$(RM) $(OBJPATH)/*.o $(OBJPATH)/*.d $(OUTDIR)$(TARGET).elf $(OUTDIR)$(TARGET).68k \
	      $(OUTDIR)$(TARGET).s19 $(OUTDIR)$(TARGET).lst $(OUTDIR)$(TARGET).map
endif

clean_all: clean
	$(MAKE) all

# download via the serial interface (SW/Python_dl/dl.py)
ifeq ($(OS),Windows_NT)
  PORT ?= COM1
else
  PORT ?= /dev/ttyUSB0
endif
BAUD   ?= 115200
PYTHON ?= python3
load: $(OUTDIR)$(TARGET).68k
	@test -n "$(DL_PY)" || { echo "set DL_PY=<path>/SW/Python_dl/dl.py"; exit 1; }
	cd $(OUTDIR) && $(PYTHON) $(DL_PY) -p $(PORT) -b $(BAUD) -u $(TARGET).68k
