# Project Monolith: Apex — GCC Toolchain Definition (Host + Dual-Arch Target)

HOST_CC     := gcc
HOST_CFLAGS := -O2 -Wall -Wextra -Werror -Ipublic/include

CC          := gcc
AS          := gcc
LD          := ld
OBJCOPY     := objcopy

ifeq ($(ARCH),amd64)
    ARCH_FL  := -m64
    CFLAGS   := $(ARCH_FL) -ffreestanding -nostdlib -fno-builtin -fno-stack-protector \
                -mcmodel=kernel -mno-red-zone -mno-sse -mno-mmx -fno-pic -fno-pie \
                -O2 -Wall -Wextra -Werror $(INCLUDES)
    USER_CFLAGS := $(ARCH_FL) -ffreestanding -nostdlib -fno-builtin -fno-stack-protector \
                   -mno-red-zone -fPIC -O2 -Wall -Wextra -Werror
    ASFLAGS  := $(ARCH_FL) -ffreestanding -nostdlib -c
    LDFLAGS  := -m elf_x86_64 -T tools/apex_amd64.ld -nostdlib -z noexecstack -z max-page-size=0x1000
    USER_LD  := -m elf_x86_64 -T tools/native_amd64.ld -nostdlib
else
    ARCH_FL  := -m32
    CFLAGS   := $(ARCH_FL) -ffreestanding -nostdlib -fno-builtin -fno-stack-protector \
                -fno-pic -fno-pie -O2 -Wall -Wextra -Werror $(INCLUDES)
    USER_CFLAGS := $(ARCH_FL) -ffreestanding -nostdlib -fno-builtin -fno-stack-protector \
                   -fno-pic -fno-pie -O2 -Wall -Wextra -Werror
    ASFLAGS  := $(ARCH_FL) -ffreestanding -nostdlib -c
    LDFLAGS  := -m elf_i386 -T tools/apex_i386.ld -nostdlib -z noexecstack
    USER_LD  := -m elf_i386 -T tools/native_i386.ld -nostdlib
endif
