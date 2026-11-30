# Project Monolith: Apex — Clang/LLVM Toolchain Definition (Host + Dual-Arch Target)

HOST_CC     := clang
HOST_CFLAGS := -O2 -Wall -Wextra -Werror -Ipublic/include

CC          := clang
AS          := clang
LD          := ld.lld
OBJCOPY     := llvm-objcopy

ifeq ($(ARCH),amd64)
    ARCH_FL  := --target=x86_64-unknown-none-elf
    CFLAGS   := $(ARCH_FL) -ffreestanding -nostdlib -fno-builtin -fno-stack-protector \
                -mcmodel=kernel -mno-red-zone -mno-sse -mno-mmx -fno-pic -fno-pie \
                -O2 -Wall -Wextra -Werror $(INCLUDES)
    USER_CFLAGS := $(ARCH_FL) -ffreestanding -nostdlib -fno-builtin -fno-stack-protector \
                   -mno-red-zone -fPIC -O2 -Wall -Wextra -Werror
    ASFLAGS  := $(ARCH_FL) -ffreestanding -nostdlib -c
    LDFLAGS  := -m elf_x86_64 -T tools/apex_amd64.ld -nostdlib
    USER_LD  := -m elf_x86_64 -T tools/native_amd64.ld -nostdlib
else
    ARCH_FL  := --target=i686-unknown-none-elf
    CFLAGS   := $(ARCH_FL) -ffreestanding -nostdlib -fno-builtin -fno-stack-protector \
                -fno-pic -fno-pie -O2 -Wall -Wextra -Werror $(INCLUDES)
    USER_CFLAGS := $(ARCH_FL) -ffreestanding -nostdlib -fno-builtin -fno-stack-protector \
                   -fno-pic -fno-pie -O2 -Wall -Wextra -Werror
    ASFLAGS  := $(ARCH_FL) -ffreestanding -nostdlib -c
    LDFLAGS  := -m elf_i386 -T tools/apex_i386.ld -nostdlib
    USER_LD  := -m elf_i386 -T tools/native_i386.ld -nostdlib
endif
