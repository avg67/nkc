# libnkc.a: JADOS system calls for newlib (open/read/write/...), C++ support without exceptions
#   make                build libnkc.a (NKC_CPU=2, NKC_ARCH=-m68000 default, see nkc_tools.mk)
#   make install        copy it to the multilib directory $(GCCDIR)/m68k-elf/lib/$(NKC_MULTIDIR)/
#   e.g. 68020 without FPU: make clean all install NKC_ARCH="-m68020 -msoft-float"
include nkc_tools.mk

SRC =   newlib_stubs.c \
        system/open.c \
        system/close.c \
        system/creat.c \
        system/dup.c \
        system/ioctl.c \
        system/isatty.c \
        system/lseek.c \
        system/read.c \
        system/stat.c \
        system/write.c \
        system/jfile.c

# C++ support (libstdc++ without exceptions)
CPPSRC = nothrow.cpp

OBJ = $(SRC:.c=.o) $(CPPSRC:.cpp=.o)

TARGET = libnkc.a

INCLUDES = -I.

CFLAGS   = -g -Os $(NKC_ARCH) -Wall -fomit-frame-pointer -std=gnu99 -Dndrcomp -DUSE_JADOS -Dcpu=$(NKC_CPU)
CPPFLAGS = -g -Os $(NKC_ARCH) -Wall -fomit-frame-pointer -std=gnu++11 -fno-exceptions -fno-rtti \
           -ffunction-sections -fdata-sections -Dcpu=$(NKC_CPU)

.SUFFIXES:

all: $(TARGET)

%.o : %.c
	$(CC) $(INCLUDES) $(CFLAGS) -c $< -o $@

%.o : %.cpp
	$(CXX) $(INCLUDES) $(CPPFLAGS) -c $< -o $@

$(TARGET): $(OBJ)
	$(RM) $@
	$(AR) rc $@ $^
	$(RANLIB) $@

.PHONY: install clean
install: $(TARGET)
	cp $(TARGET) $(GCCDIR)/m68k-elf/lib/$(NKC_MULTIDIR)/

clean:
	$(RM) $(OBJ) $(TARGET)
