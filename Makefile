# Project Monolith: Apex — Phase 13A Two-Stage Host/Target Dual-Arch Build System
.DEFAULT_GOAL := all

ifeq ($(filter grouped-target,$(.FEATURES)),)
$(error GNU Make 4.3+ is required for grouped multi-output targets ('&:'); detected MAKE_VERSION=$(MAKE_VERSION). Upgrade GNU Make (e.g. 'pkg upgrade make' on Termux or Ubuntu 22.04+))
endif
# Stage 1: Native host tools (build/host/*) sharing freestanding C libraries
# Stage 2: Target OS binaries (ARCH=i386 | ARCH=amd64) using Stage 1 host tools

ARCH      ?= amd64
TOOLCHAIN ?= gcc
RELAY     ?= 0

HOST_DIR      := build/host
HOST_MKHIVE   := $(HOST_DIR)/host_mkhive
HOST_TJFUTIL  := $(HOST_DIR)/host_tjfutil
HOST_SEHTEST  := $(HOST_DIR)/host_sehtest
HOST_SPECGEN  := $(HOST_DIR)/host_specgen
HOST_APEXTEST := $(HOST_DIR)/host_apextest
HOST_LDRTEST  := $(HOST_DIR)/host_ldrtest
HOST_K32TEST  := $(HOST_DIR)/host_k32test
HOST_W32TEST  := $(HOST_DIR)/host_w32test
HOST_COMPAT15D := $(HOST_DIR)/host_compat15d
HOST_M32TEST  := $(HOST_DIR)/host_m32test
HOST_M33TEST  := $(HOST_DIR)/host_m33test
HOST_M34TEST  := $(HOST_DIR)/host_m34test
HOST_M35TEST  := $(HOST_DIR)/host_m35test
HOST_M36TEST  := $(HOST_DIR)/host_m36test
HOST_M37TEST  := $(HOST_DIR)/host_m37test
HOST_M38TEST  := $(HOST_DIR)/host_m38test
HOST_M39TEST  := $(HOST_DIR)/host_m39test
HOST_M41TEST  := $(HOST_DIR)/host_m41test
HOST_M42TEST  := $(HOST_DIR)/host_m42test
HOST_M46TEST  := $(HOST_DIR)/host_m46test
HOST_M47TEST  := $(HOST_DIR)/host_m47_lfntest
HOST_M47VMM   := $(HOST_DIR)/host_m47_vmmtest
HOST_M47LDR   := $(HOST_DIR)/host_m47_ldrtest
HOST_M47UNW   := $(HOST_DIR)/host_m47_unwtest
HOST_TOOLS    := $(HOST_MKHIVE) $(HOST_TJFUTIL) $(HOST_SEHTEST) $(HOST_SPECGEN) $(HOST_APEXTEST) $(HOST_LDRTEST) $(HOST_K32TEST) $(HOST_W32TEST) $(HOST_COMPAT15D) $(HOST_M32TEST) $(HOST_M33TEST) $(HOST_M34TEST) $(HOST_M35TEST) $(HOST_M36TEST) $(HOST_M37TEST) $(HOST_M38TEST) $(HOST_M39TEST) $(HOST_M41TEST) $(HOST_M42TEST) $(HOST_M46TEST) $(HOST_M47TEST) $(HOST_M47VMM) $(HOST_M47LDR) $(HOST_M47UNW)

ifeq ($(RELAY),1)
SPECGEN_RELAY_FLAG := --relay
else
SPECGEN_RELAY_FLAG :=
endif

ifeq ($(ARCH),amd64)
BUILD_DIR  := build/amd64
DEPFLAGS    = -MMD -MP -MF $(@:.o=.d)
APEX_BUILD_ID ?= $(shell id=$$(git rev-parse HEAD 2>/dev/null || echo nogit); if git rev-parse --is-inside-work-tree >/dev/null 2>&1 && ! git diff --quiet HEAD -- 2>/dev/null; then id="$${id}-dirty"; fi; printf 'git-%s' "$$id")
else
BUILD_DIR  := build
DEPFLAGS   :=
endif

GEN_DIR    := $(BUILD_DIR)/generated
INCLUDES   := -Ipublic/include -I$(GEN_DIR)

include tools/toolchain-$(TOOLCHAIN).mk

# ============================================================================
# Stage 1: Native Host Tools (compiled with HOST_CC using shared C libraries)
# ============================================================================
.PHONY: host-tools host-check all clean

host-tools: $(HOST_TOOLS)

$(HOST_MKHIVE): tools/host_mkhive.c lib/apex_cmlib/cmlib.c public/include/apex_cmlib.h public/include/apex_cm.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) tools/host_mkhive.c lib/apex_cmlib/cmlib.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_mkhive (shared apex_cmlib)"

$(HOST_TJFUTIL): tools/host_tjfutil.c lib/apex_tjflib/tjflib.c public/include/apex_tjflib.h public/include/apex_tjf.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) tools/host_tjfutil.c lib/apex_tjflib/tjflib.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_tjfutil (shared apex_tjflib)"

$(HOST_SEHTEST): tools/host_sehtest.c lib/apex_seh/seh.c lib/apex_seh/seh64_asm.S public/include/apex_seh.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DAPEX_HOST_BUILD tools/host_sehtest.c lib/apex_seh/seh.c lib/apex_seh/seh64_asm.S -o $@
	@echo "[HOST STAGE 1 OK] Built native host_sehtest (shared apex_seh)"

$(HOST_SPECGEN): tools/host_specgen.c
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) tools/host_specgen.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_specgen (declarative .spec compiler)"

$(HOST_APEXTEST): tools/host_apextest.c lib/apex_test/apex_test.c lib/apex_cmlib/cmlib.c lib/apex_tjflib/tjflib.c lib/apex_seh/seh.c lib/apex_seh/seh64_asm.S public/include/apex_test.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DAPEX_HOST_BUILD tools/host_apextest.c lib/apex_test/apex_test.c lib/apex_cmlib/cmlib.c lib/apex_tjflib/tjflib.c lib/apex_seh/seh.c lib/apex_seh/seh64_asm.S -o $@
	@echo "[HOST STAGE 1 OK] Built native host_apextest (dual-mode regression suite)"

$(HOST_LDRTEST): tools/host_ldrtest.c lib/apex_ldr/ldr.c public/include/apex_ldr.h public/include/apex_pe.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) tools/host_ldrtest.c lib/apex_ldr/ldr.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_ldrtest (PE/DLL IAT + API-Set)"

$(HOST_K32TEST): tools/host_k32test.c lib/apex_k32/k32.c public/include/apex_k32.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DAPEX_HOST_BUILD tools/host_k32test.c lib/apex_k32/k32.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_k32test (CP_UTF8 + LastError + Compat IOCTL)"

$(HOST_W32TEST): tools/host_w32test.c lib/apex_win32/win32_subsys.c lib/apex_k32/k32.c lib/apex_ldr/ldr.c public/include/apex_win32_subsys.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DAPEX_HOST_BUILD tools/host_w32test.c lib/apex_win32/win32_subsys.c lib/apex_k32/k32.c lib/apex_ldr/ldr.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_w32test (USER32 + GDI32 DIB/BitBlt + Wine/Qt5 Policy)"

$(HOST_COMPAT15D): tools/host_compat15d.c lib/apex_compat/compat_net_reg.c lib/apex_win32/win32_subsys.c lib/apex_k32/k32.c lib/apex_ldr/ldr.c public/include/apex_compat_net_reg.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DAPEX_HOST_BUILD tools/host_compat15d.c lib/apex_compat/compat_net_reg.c lib/apex_win32/win32_subsys.c lib/apex_k32/k32.c lib/apex_ldr/ldr.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_compat15d (Phase 15D End-to-End Compat Harness)"

$(HOST_DIR)/ros_null_host.o: third_party/imported/ros-null-drv/null.c public/include/ddk/wdm.h public/include/apex_drv.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DAPEX_HOST_BUILD -fshort-wchar -Ipublic/include/ddk -DDriverEntry=RosNullDriverEntry -Wno-unused-parameter -c $< -o $@

$(HOST_M32TEST): tools/host_m32test.c base/ntos/ob/ob.c base/ntos/io/io.c base/ntos/io/io_irq_dpc.c base/ntos/io/io_mdl.c drivers/bus/pci_bus.c base/ntos/mm/amd64/mm_dma64.c $(HOST_DIR)/ros_null_host.o public/include/apex_drv.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DAPEX_HOST_BUILD tools/host_m32test.c base/ntos/ob/ob.c base/ntos/io/io.c base/ntos/io/io_irq_dpc.c base/ntos/io/io_mdl.c drivers/bus/pci_bus.c base/ntos/mm/amd64/mm_dma64.c $(HOST_DIR)/ros_null_host.o -o $@
	@echo "[HOST STAGE 1 OK] Built native host_m32test (M32 NT Driver Foundation + ReactOS null.c)"

$(HOST_M33TEST): tools/host_m33test.c windows/core/gdi_surf.c windows/core/user_wm.c public/include/apex_gdi_user.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DAPEX_HOST_BUILD tools/host_m33test.c windows/core/gdi_surf.c windows/core/user_wm.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_m33test (M33 GDI/USER & Software Display Foundation)"

$(HOST_M34TEST): tools/host_m34test.c drivers/fs/ext2.c public/include/apex_ext2.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DAPEX_HOST_BUILD tools/host_m34test.c drivers/fs/ext2.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_m34test (M34 Storage & Writable ext2 >4GiB)"

$(HOST_M35TEST): tools/host_m35test.c lib/apex_rt/rt_cfg.c lib/apex_ldr/ldr.c public/include/apex_rt_cfg.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DAPEX_HOST_BUILD tools/host_m35test.c lib/apex_rt/rt_cfg.c lib/apex_ldr/ldr.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_m35test (M35 Runtime, Loader & Config Contracts)"

$(HOST_M36TEST): tools/host_m36test.c net/tcpip/net_stack_m36.c public/include/apex_net_m36.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DAPEX_HOST_BUILD tools/host_m36test.c net/tcpip/net_stack_m36.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_m36test (M36 Network Driver & Application Sockets)"

$(HOST_M37TEST): tools/host_m37test.c drivers/audio/ac97_audio.c public/include/apex_audio_m37.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DAPEX_HOST_BUILD tools/host_m37test.c drivers/audio/ac97_audio.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_m37test (M37 Full-Duplex AC'97 Audio & PCM Mixer)"

$(HOST_M38TEST): tools/host_m38test.c lib/apex_compat/wine_dll_m38.c public/include/apex_wine_m38.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DAPEX_HOST_BUILD tools/host_m38test.c lib/apex_compat/wine_dll_m38.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_m38test (M38 Wine DLL Integration & Qualification)"

$(HOST_M39TEST): tools/host_m39test.c lib/apex_compat/qt_widgets_m39.c lib/apex_compat/wine_dll_m38.c windows/core/gdi_surf.c windows/core/user_wm.c drivers/fs/ext2.c public/include/apex_qt_m39.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DAPEX_HOST_BUILD tools/host_m39test.c lib/apex_compat/qt_widgets_m39.c lib/apex_compat/wine_dll_m38.c windows/core/gdi_surf.c windows/core/user_wm.c drivers/fs/ext2.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_m39test (M39 Qt Widgets & qwindows Qualification)"

$(HOST_M41TEST): tools/host_m41test.c base/setup/install_engine.c base/setup/installer_logo.c drivers/fs/ext2.c public/include/apex_install.h public/include/apex_installer_logo.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DAPEX_HOST_BUILD tools/host_m41test.c base/setup/install_engine.c base/setup/installer_logo.c drivers/fs/ext2.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_m41test (M41 Installation Engine & Independent Boot)"

$(HOST_M42TEST): tools/host_m42test.c base/setup/gui_installer.c base/setup/install_engine.c base/setup/installer_logo.c windows/core/gdi_surf.c windows/core/user_wm.c windows/core/font.c drivers/fs/ext2.c lib/apex_compat/wine_dll_m38.c lib/apex_compat/qt_widgets_m39.c public/include/apex_gui_installer.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -I$(GEN_DIR) -DAPEX_HOST_BUILD tools/host_m42test.c base/setup/gui_installer.c base/setup/install_engine.c base/setup/installer_logo.c windows/core/gdi_surf.c windows/core/user_wm.c windows/core/font.c drivers/fs/ext2.c lib/apex_compat/wine_dll_m38.c lib/apex_compat/qt_widgets_m39.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_m42test (M42 Graphical Installer & Integrated Acceptance)"

$(HOST_M46TEST): tools/host_m46test.c drivers/video/virtio_gpu.c drivers/bus/pci_bus.c public/include/apex_win32k.h public/include/apex_drv.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DAPEX_HOST_BUILD tools/host_m46test.c drivers/video/virtio_gpu.c drivers/bus/pci_bus.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_m46test (M46 Virtio-GPU 2D Capability & Mode Tests)"

$(HOST_M47TEST): tools/host_m47_lfntest.c drivers/fs/fat32.c public/include/apex_io.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DAPEX_HOST_BUILD tools/host_m47_lfntest.c drivers/fs/fat32.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_m47_lfntest (M47 Read-Only FAT32 LFN & Streaming Reader)"

$(HOST_M47VMM): tools/host_m47_vmmtest.c drivers/fs/fat32.c lib/apex_ldr/ldr.c public/include/apex_io.h public/include/apex_ldr.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DAPEX_HOST_BUILD tools/host_m47_vmmtest.c drivers/fs/fat32.c lib/apex_ldr/ldr.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_m47_vmmtest (M47-2 35 MiB Streaming PE64 & Reloc Tests)"

$(HOST_M47LDR): tools/host_m47_ldrtest.c lib/apex_ldr/ldr.c public/include/apex_ldr.h public/include/apex_pe.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DAPEX_HOST_BUILD tools/host_m47_ldrtest.c lib/apex_ldr/ldr.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_m47_ldrtest (M47-4 Topological DllMain, TLS Dir 9 & .pdata Dir 3)"

$(HOST_M47UNW): tools/host_m47_unwtest.c public/include/apex_seh_x64.h
	@mkdir -p $(HOST_DIR)
	$(HOST_CC) $(HOST_CFLAGS) -DAPEX_HOST_BUILD tools/host_m47_unwtest.c -o $@
	@echo "[HOST STAGE 1 OK] Built native host_m47_unwtest (M47-5 x64 .pdata & UNWIND_INFO Virtual Unwind)"

host-check: $(HOST_TOOLS)
	$(HOST_TJFUTIL) --self-test
	$(HOST_SEHTEST)
	$(HOST_APEXTEST)
	$(HOST_LDRTEST)
	$(HOST_K32TEST)
	$(HOST_W32TEST)
	$(HOST_COMPAT15D)
	$(HOST_M32TEST)
	$(HOST_M33TEST)
	$(HOST_M34TEST)
	$(HOST_M35TEST)
	$(HOST_M36TEST)
	$(HOST_M37TEST)
	$(HOST_M38TEST)
	$(HOST_M39TEST)
	$(HOST_M41TEST)
	$(HOST_M42TEST)
	$(HOST_M46TEST)
	$(HOST_M47TEST)
	$(HOST_M47VMM)
	$(HOST_M47LDR)
	$(HOST_M47UNW)
	python3 tools/m47_qual/check_media_capacity.py --self-test
	python3 tools/stage_compat_runtime.py --manifest mergedcomponents/wine_tier_manifest.inf --out-json build/compat_stage_manifest.json --out-header build/generated/apex_compat_manifest.h


NTDLL_DEF    := $(GEN_DIR)/ntdll.def
NTDLL_STUBS  := $(GEN_DIR)/ntdll_stubs.c
NTDLL_EXPHDR := $(GEN_DIR)/ntdll_exports.h
NTDLL_STUB_O := $(BUILD_DIR)/ntdll_stubs.o

USER32_DEF    := $(GEN_DIR)/user32.def
USER32_STUBS  := $(GEN_DIR)/user32_stubs.c
USER32_EXPHDR := $(GEN_DIR)/user32_exports.h
USER32_STUB_O := $(BUILD_DIR)/user32_stubs.o

KERNEL32_DEF    := $(GEN_DIR)/kernel32.def
KERNEL32_STUBS  := $(GEN_DIR)/kernel32_stubs.c
KERNEL32_EXPHDR := $(GEN_DIR)/kernel32_exports.h
KERNEL32_STUB_O := $(BUILD_DIR)/kernel32_stubs.o

GDI32_DEF    := $(GEN_DIR)/gdi32.def
GDI32_STUBS  := $(GEN_DIR)/gdi32_stubs.c
GDI32_EXPHDR := $(GEN_DIR)/gdi32_exports.h
GDI32_STUB_O := $(BUILD_DIR)/gdi32_stubs.o

ADVAPI32_DEF    := $(GEN_DIR)/advapi32.def
ADVAPI32_STUBS  := $(GEN_DIR)/advapi32_stubs.c
ADVAPI32_EXPHDR := $(GEN_DIR)/advapi32_exports.h
ADVAPI32_STUB_O := $(BUILD_DIR)/advapi32_stubs.o

WS2_DEF    := $(GEN_DIR)/ws2_32.def
WS2_STUBS  := $(GEN_DIR)/ws2_32_stubs.c
WS2_EXPHDR := $(GEN_DIR)/ws2_32_exports.h
WS2_STUB_O := $(BUILD_DIR)/ws2_32_stubs.o

SPEC_ARTIFACTS := $(NTDLL_DEF) $(NTDLL_STUB_O) $(USER32_DEF) $(USER32_STUB_O) $(KERNEL32_DEF) $(KERNEL32_STUB_O) $(GDI32_DEF) $(GDI32_STUB_O) $(ADVAPI32_DEF) $(ADVAPI32_STUB_O) $(WS2_DEF) $(WS2_STUB_O)
FONTS_PAK    := $(BUILD_DIR)/FONTS.PAK
FONTS_HDR    := $(GEN_DIR)/apex_fonts_data.h
$(HOST_M42TEST): $(FONTS_HDR)

$(FONTS_PAK) $(FONTS_HDR) &: tools/mkfontpack.py
	@mkdir -p $(GEN_DIR)
	python3 tools/mkfontpack.py $(FONTS_PAK) $(FONTS_HDR)

$(BUILD_DIR)/windows/core/font.o: windows/core/font.c $(FONTS_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(DEPFLAGS) -c windows/core/font.c -o $@
ICONS_PAK    := $(BUILD_DIR)/ICONS.PAK
ICONS_HDR    := $(GEN_DIR)/apex_icons_data.h

$(ICONS_PAK) $(ICONS_HDR) &: tools/mkiconpack.py
	@mkdir -p $(GEN_DIR)
	python3 tools/mkiconpack.py $(ICONS_PAK) $(ICONS_HDR)

$(BUILD_DIR)/windows/core/icon.o: windows/core/icon.c $(ICONS_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(DEPFLAGS) -c windows/core/icon.c -o $@



$(NTDLL_DEF) $(NTDLL_STUBS) $(NTDLL_EXPHDR) &: base/ntdll/ntdll.spec $(HOST_SPECGEN)
	@mkdir -p $(GEN_DIR)
	$(HOST_SPECGEN) --spec base/ntdll/ntdll.spec --module ntdll.dll --arch $(ARCH) \
	  --def $(NTDLL_DEF) --stubs $(NTDLL_STUBS) --header $(NTDLL_EXPHDR) $(SPECGEN_RELAY_FLAG)

$(USER32_DEF) $(USER32_STUBS) $(USER32_EXPHDR) &: base/subsys/user32.spec $(HOST_SPECGEN)
	@mkdir -p $(GEN_DIR)
	$(HOST_SPECGEN) --spec base/subsys/user32.spec --module user32.dll --arch $(ARCH) \
	  --def $(USER32_DEF) --stubs $(USER32_STUBS) --header $(USER32_EXPHDR) $(SPECGEN_RELAY_FLAG)

$(NTDLL_STUB_O): $(NTDLL_STUBS) $(NTDLL_EXPHDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(DEPFLAGS) -c $(NTDLL_STUBS) -o $@

$(USER32_STUB_O): $(USER32_STUBS) $(USER32_EXPHDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(DEPFLAGS) -c $(USER32_STUBS) -o $@

$(KERNEL32_DEF) $(KERNEL32_STUBS) $(KERNEL32_EXPHDR) &: base/subsys/kernel32.spec $(HOST_SPECGEN)
	@mkdir -p $(GEN_DIR)
	$(HOST_SPECGEN) --spec base/subsys/kernel32.spec --module kernel32.dll --arch $(ARCH) \
	  --def $(KERNEL32_DEF) --stubs $(KERNEL32_STUBS) --header $(KERNEL32_EXPHDR) $(SPECGEN_RELAY_FLAG)

$(KERNEL32_STUB_O): $(KERNEL32_STUBS) $(KERNEL32_EXPHDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(DEPFLAGS) -c $(KERNEL32_STUBS) -o $@

$(GDI32_DEF) $(GDI32_STUBS) $(GDI32_EXPHDR) &: base/subsys/gdi32.spec $(HOST_SPECGEN)
	@mkdir -p $(GEN_DIR)
	$(HOST_SPECGEN) --spec base/subsys/gdi32.spec --module gdi32.dll --arch $(ARCH) \
	  --def $(GDI32_DEF) --stubs $(GDI32_STUBS) --header $(GDI32_EXPHDR) $(SPECGEN_RELAY_FLAG)

$(GDI32_STUB_O): $(GDI32_STUBS) $(GDI32_EXPHDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(DEPFLAGS) -c $(GDI32_STUBS) -o $@

$(ADVAPI32_DEF) $(ADVAPI32_STUBS) $(ADVAPI32_EXPHDR) &: base/subsys/advapi32.spec $(HOST_SPECGEN)
	@mkdir -p $(GEN_DIR)
	$(HOST_SPECGEN) --spec base/subsys/advapi32.spec --module advapi32.dll --arch $(ARCH) \
	  --def $(ADVAPI32_DEF) --stubs $(ADVAPI32_STUBS) --header $(ADVAPI32_EXPHDR) $(SPECGEN_RELAY_FLAG)

$(ADVAPI32_STUB_O): $(ADVAPI32_STUBS) $(ADVAPI32_EXPHDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(DEPFLAGS) -c $(ADVAPI32_STUBS) -o $@

$(WS2_DEF) $(WS2_STUBS) $(WS2_EXPHDR) &: base/subsys/ws2_32.spec $(HOST_SPECGEN)
	@mkdir -p $(GEN_DIR)
	$(HOST_SPECGEN) --spec base/subsys/ws2_32.spec --module ws2_32.dll --arch $(ARCH) \
	  --def $(WS2_DEF) --stubs $(WS2_STUBS) --header $(WS2_EXPHDR) $(SPECGEN_RELAY_FLAG)

$(WS2_STUB_O): $(WS2_STUBS) $(WS2_EXPHDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(DEPFLAGS) -c $(WS2_STUBS) -o $@

# ============================================================================
# Stage 2: Target OS Build (ARCH=amd64 vs ARCH=i386)
# ============================================================================
ifeq ($(ARCH),amd64)
KERNEL     := $(BUILD_DIR)/apex_krnl64.elf
NATIVE_ELF := $(BUILD_DIR)/native_hello64.elf
NATIVE_BIN := $(BUILD_DIR)/native_hello64.bin
NATIVE_EXE := $(BUILD_DIR)/native_hello64.exe
NATIVE_HDR := $(GEN_DIR)/native_pe64_image.h
CMD_ELF    := $(BUILD_DIR)/cmd64.elf
CMD_BIN    := $(BUILD_DIR)/cmd64.bin
CMD_EXE    := $(BUILD_DIR)/cmd64.exe
CMD_HDR    := $(GEN_DIR)/cmd64_image.h
GUI_ELF    := $(BUILD_DIR)/guiapp64.elf
GUI_BIN    := $(BUILD_DIR)/guiapp64.bin
GUI_EXE    := $(BUILD_DIR)/guiapp64.exe
GUI_HDR    := $(GEN_DIR)/guiapp64_image.h
K32_ELF    := $(BUILD_DIR)/kernel32_pe64.elf
K32_BIN    := $(BUILD_DIR)/kernel32_pe64.bin
KERNEL32_DLL := $(BUILD_DIR)/KERNEL32.DLL
MSVCRT_ELF   := $(BUILD_DIR)/msvcrt_pe64.elf
MSVCRT_BIN   := $(BUILD_DIR)/msvcrt_pe64.bin
MSVCRT_DLL   := $(BUILD_DIR)/MSVCRT.DLL
USER32_ELF   := $(BUILD_DIR)/user32_pe64.elf
USER32_BIN   := $(BUILD_DIR)/user32_pe64.bin
USER32_DLL   := $(BUILD_DIR)/USER32.DLL
GDI32_ELF    := $(BUILD_DIR)/gdi32_pe64.elf
GDI32_BIN    := $(BUILD_DIR)/gdi32_pe64.bin
GDI32_DLL    := $(BUILD_DIR)/GDI32.DLL
W32H_ELF   := $(BUILD_DIR)/win32hello64.elf
W32H_BIN   := $(BUILD_DIR)/win32hello64.bin
WIN32HEL_EXE := $(BUILD_DIR)/WIN32HEL.EXE
EXTHELLO_EXE := $(BUILD_DIR)/EXTHELLO.EXE
EXTMOD_DLL   := $(BUILD_DIR)/EXTMOD.DLL
EXTFAIL_DLL  := $(BUILD_DIR)/EXTFAIL.DLL
EXTM12_EXE   := $(BUILD_DIR)/EXTM12.EXE
EXTM17A_DLL  := $(BUILD_DIR)/EXTM17A.DLL
EXTM17F_DLL  := $(BUILD_DIR)/EXTM17F.DLL
SHLWAPI_DLL  := $(BUILD_DIR)/SHLWAPI.DLL
VERSION_DLL  := $(BUILD_DIR)/VERSION.DLL
QWINDOWS_DLL := $(BUILD_DIR)/QWINDOWS.DLL
APEXQT_EXE   := $(BUILD_DIR)/APEXQT.EXE
EXTM17_EXE   := $(BUILD_DIR)/EXTM17.EXE
EXTM18_EXE   := $(BUILD_DIR)/EXTM18.EXE
EXTM19_EXE   := $(BUILD_DIR)/EXTM19.EXE
EXTM19C_EXE  := $(BUILD_DIR)/EXTM19C.EXE
EXTM20_EXE   := $(BUILD_DIR)/EXTM20.EXE
EXTM21_EXE   := $(BUILD_DIR)/EXTM21.EXE
EXTM23_EXE   := $(BUILD_DIR)/EXTM23.EXE
EXTM24_EXE   := $(BUILD_DIR)/EXTM24.EXE
EXTM24C_EXE  := $(BUILD_DIR)/EXTM24C.EXE
EXTM25_EXE   := $(BUILD_DIR)/EXTM25.EXE
EXTM25C_EXE  := $(BUILD_DIR)/EXTM25C.EXE
EXTM26_EXE   := $(BUILD_DIR)/EXTM26.EXE
EXTM27_EXE   := $(BUILD_DIR)/EXTM27.EXE
EXTM28_EXE   := $(BUILD_DIR)/EXTM28.EXE
EXTM29_EXE   := $(BUILD_DIR)/EXTM29.EXE
EXTM29L_EXE  := $(BUILD_DIR)/EXTM29L.EXE
M27_DOC_FIX  := apps/ext_compat/m27_doc.md
M27_DATA_FIX := apps/ext_compat/m27_data.bin
M27_BAD_FIX  := apps/ext_compat/m27_bad.gz
EXTCKSUM_EXE := $(BUILD_DIR)/EXTCKSUM.EXE
M13_FIXTURE  := apps/ext_compat/m13_fixture.txt
XXD_SRC      := third_party/xxd/xxd.c
XXD_EXE      := $(BUILD_DIR)/XXD.EXE
M16_FIXTURE  := apps/ext_compat/m16_fixture.txt
HAVE_XXD_SRC := $(wildcard $(XXD_SRC))
ZLIB_DIR     := third_party/zlib
ZLIB_SRCS    := $(addprefix $(ZLIB_DIR)/,test/minigzip.c adler32.c compress.c crc32.c deflate.c gzclose.c gzlib.c gzread.c gzwrite.c infback.c inffast.c inflate.c inftrees.c trees.c uncompr.c zutil.c)
MINIGZIP_EXE := $(BUILD_DIR)/MINIGZIP.EXE
HAVE_ZLIB_SRC := $(wildcard $(ZLIB_DIR)/test/minigzip.c)
MD4C_DIR     := third_party/md4c
MD4C_SRCS    := $(addprefix $(MD4C_DIR)/,src/md4c.c src/md4c-html.c src/entity.c md2html/cmdline.c md2html/md2html.c)
MD2HTML_EXE  := $(BUILD_DIR)/MD2HTML.EXE
HAVE_MD4C_SRC := $(wildcard $(MD4C_DIR)/md2html/md2html.c)
HAVE_MINGW64 := $(shell command -v x86_64-w64-mingw32-gcc 2>/dev/null)
SYSTEM_HIV := $(BUILD_DIR)/SYSTEM.HIV
TJF_IMG    := $(BUILD_DIR)/apex_tjf64.img
DISK_IMG   := $(BUILD_DIR)/apex_disk64.img

ASM_SRCS := \
    base/boot/amd64/boot64.S \
    base/ntos/ke/amd64/arch64_asm.S \
    base/ntos/ke/amd64/ctx64.S \
    lib/apex_seh/seh64_asm.S

C_SRCS := \
    lib/apex_cmlib/cmlib.c \
    lib/apex_tjflib/tjflib.c \
    lib/apex_seh/seh.c \
    lib/apex_test/apex_test.c \
    lib/apex_ldr/ldr.c \
    lib/apex_k32/k32.c \
    lib/apex_win32/win32_subsys.c \
    lib/apex_compat/compat_net_reg.c \
    base/ntos/ke/amd64/arch64.c \
    base/ntos/ke/amd64/sched64.c \
    base/ntos/ke/amd64/sysmon64.c \
    base/ntos/ke/amd64/csprng64.c \
    base/ntos/ke/amd64/hal64_bridge.c \
    base/ntos/mm/amd64/vmm64.c \
    base/ntos/mm/amd64/mm_vad64.c \
                base/ntos/ke/amd64/m66_exec.c \
                base/ntos/ke/amd64/sys_net.c \
                base/ntos/ke/amd64/sys_sysmon.c \
                base/ntos/ke/amd64/sys_m66.c \
                base/ntos/ke/amd64/sys_m67.c \
                base/ntos/ke/amd64/m68_seh_winlogon.c \
                base/ntos/ke/amd64/sys_m68.c \
                windows/core/m67_win32k.c \
                base/ntos/init/init_registry64.c \
    base/ntos/ob/ob.c \
    base/ntos/io/io.c \
    base/ntos/io/io_irq_dpc.c \
    base/ntos/io/io_mdl.c \
    base/ntos/io/m32_selftest.c \
    base/ntos/mm/amd64/mm_dma64.c \
    drivers/bus/pci_bus.c \
    drivers/bus/pcie_ecam.c \
    third_party/imported/ros-null-drv/null.c \
    base/ntos/cm/cm.c \
    base/ntos/lpc/lpc.c \
    base/ntos/se/se.c \
    base/ntos/se/eventlog.c \
    drivers/storage/ata_pio.c \
    drivers/storage/atapi.c \
    drivers/storage/ahci.c \
    drivers/storage/scsi_core.c \
    drivers/storage/nvme.c \
    drivers/storage/virtio_scsi.c \
    drivers/storage/blk_core.c \
    drivers/storage/part_mgr.c \
    base/ntos/ke/amd64/ssdt2_blk64.c \
    base/ntos/init/shell64_storage.c \
    drivers/fs/fat32.c \
    drivers/fs/iso9660.c \
    drivers/fs/tjf.c \
    drivers/acpi/acpi_pm.c \
    base/setup/setup_sif.c \
    base/setup/oobe_gui.c \
    base/setup/installer_logo.c \
    base/setup/install_engine.c \
    base/setup/m41_selftest.c \
    base/setup/gui_installer.c \
    base/setup/m42_selftest.c \
    base/boot/multiboot2.c \
    drivers/video/gop_fb.c \
    drivers/video/bga_fb.c \
    drivers/video/virtio_gpu.c \
    drivers/usb/xhci.c \
    drivers/input/ps2_input.c \
    windows/core/win32k.c \
	windows/core/clipboard.c \
    windows/core/gdi_surf.c \
    windows/core/user_wm.c \
    windows/core/m33_selftest.c \
    drivers/fs/ext2.c \
    drivers/fs/m34_selftest.c \
    lib/apex_rt/rt_cfg.c \
    lib/apex_rt/m35_selftest.c \
    windows/core/font.c \
    windows/core/icon.c \
    windows/core/theme.c \
    windows/core/wallpaper.c \
    windows/core/splash.c \
    shell/desktop.c \
    apps/settings_app.c \
    apps/explorer_app.c \
    apps/productivity_apps.c \
    apps/browser_app.c \
    apps/media_player_app.c \
    apps/games_app.c \
    apps/foss_suite_app.c \
    apps/clock_app.c \
    net/ndis/ndis.c \
    net/tcpip/tcpip.c \
    net/tcpip/net_stack_m36.c \
    net/tcpip/m36_selftest.c \
    net/tcpip/m44_net_qual.c \
    net/tcpip/net_live.c \
    drivers/audio/ac97_audio.c \
    drivers/audio/m37_selftest.c \
    drivers/audio/ac97_hw_m44.c \
    lib/apex_compat/wine_dll_m38.c \
    lib/apex_compat/m38_selftest.c \
    lib/apex_compat/qt_widgets_m39.c \
    lib/apex_compat/m39_selftest.c \
    termsrv/session.c \
    base/ntos/init/main64.c

OBJS := $(patsubst %.S,$(BUILD_DIR)/%.o,$(ASM_SRCS)) \
        $(patsubst %.c,$(BUILD_DIR)/%.o,$(C_SRCS))

all: host-tools $(SPEC_ARTIFACTS) $(FONTS_PAK) $(ICONS_PAK) $(KERNEL) $(DISK_IMG) $(TJF_IMG)

$(BUILD_DIR)/base/ntdll/ntdll_native64.o: base/ntdll/ntdll_native64.c
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) $(DEPFLAGS) -c $< -o $@

$(NATIVE_ELF): $(BUILD_DIR)/base/ntdll/ntdll_native64.o tools/native_amd64.ld
	$(LD) $(USER_LD) $< -o $@

$(NATIVE_BIN): $(NATIVE_ELF)
	$(OBJCOPY) -O binary $< $@

$(NATIVE_HDR) $(NATIVE_EXE) &: $(NATIVE_BIN) tools/mkpe64.py
	@mkdir -p $(GEN_DIR) $(dir $(NATIVE_EXE))
	python3 tools/mkpe64.py $(NATIVE_BIN) $(NATIVE_EXE) $(NATIVE_HDR)
	@echo "[AMD64 STAGE 2 OK] Generated PE32+ Native image: $(NATIVE_EXE)"

$(BUILD_DIR)/base/cmd/cmd64.o: base/cmd/cmd64.c base/subsys/win32_user64.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) $(DEPFLAGS) -c $< -o $@

$(CMD_ELF): $(BUILD_DIR)/base/cmd/cmd64.o tools/native_amd64.ld
	$(LD) $(USER_LD) $< -o $@

$(CMD_BIN): $(CMD_ELF)
	$(OBJCOPY) -O binary $< $@

$(CMD_EXE) $(CMD_HDR) &: $(CMD_BIN) tools/mkpe64.py
	@mkdir -p $(GEN_DIR) $(dir $(CMD_EXE))
	python3 tools/mkpe64.py $(CMD_BIN) $(CMD_EXE) $(CMD_HDR)
	@echo "[AMD64 STAGE 2 OK] Generated PE32+ Ring 3 CMD.EXE: $(CMD_EXE)"

$(BUILD_DIR)/base/guiapp/guiapp64.o: base/guiapp/guiapp64.c base/subsys/win32_user64.h
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) $(DEPFLAGS) -c $< -o $@

$(GUI_ELF): $(BUILD_DIR)/base/guiapp/guiapp64.o tools/native_amd64.ld
	$(LD) $(USER_LD) $< -o $@

$(GUI_BIN): $(GUI_ELF)
	$(OBJCOPY) -O binary $< $@

$(GUI_EXE) $(GUI_HDR) &: $(GUI_BIN) tools/mkpe64.py
	@mkdir -p $(GEN_DIR) $(dir $(GUI_EXE))
	python3 tools/mkpe64.py $(GUI_BIN) $(GUI_EXE) $(GUI_HDR)
	@echo "[AMD64 STAGE 2 OK] Generated PE32+ Ring 3 GUIAPP.EXE: $(GUI_EXE)"

$(SYSTEM_HIV): mergedcomponents/hivesys.inf $(HOST_MKHIVE)
	@mkdir -p $(dir $@)
	$(HOST_MKHIVE) mergedcomponents/hivesys.inf $(SYSTEM_HIV) --verify

$(TJF_IMG): $(HOST_TJFUTIL)
	@mkdir -p $(dir $@)
	$(HOST_TJFUTIL) --format $(TJF_IMG)

$(BUILD_DIR)/base/subsys/kernel32_pe64.o: base/subsys/kernel32_pe64.c
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) $(DEPFLAGS) -c $< -o $@

$(K32_ELF): $(BUILD_DIR)/base/subsys/kernel32_pe64.o tools/dll_amd64.ld
	$(LD) -m elf_x86_64 -T tools/dll_amd64.ld -nostdlib $< -o $@

$(K32_BIN): $(K32_ELF)
	$(OBJCOPY) -O binary $< $@

$(KERNEL32_DLL): $(K32_ELF) $(K32_BIN) base/subsys/contracts/kernel32.exports.json tools/mkpe64_dll.py
	python3 tools/mkpe64_dll.py --contract base/subsys/contracts/kernel32.exports.json $(K32_ELF) $(K32_BIN) $(KERNEL32_DLL)

$(BUILD_DIR)/base/subsys/win32hello64.o: base/subsys/win32hello64.c
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) $(DEPFLAGS) -c $< -o $@

$(W32H_ELF): $(BUILD_DIR)/base/subsys/win32hello64.o tools/native_amd64.ld
	$(LD) $(USER_LD) $< -o $@

$(W32H_BIN): $(W32H_ELF)
	$(OBJCOPY) -O binary $< $@

$(WIN32HEL_EXE): $(W32H_BIN) tools/mkpe64_imp.py
	python3 tools/mkpe64_imp.py $(W32H_BIN) $(WIN32HEL_EXE)

$(BUILD_DIR)/base/subsys/msvcrt_pe64.o: base/subsys/msvcrt_pe64.c
	@mkdir -p $(dir $@)
	$(CC) $(filter-out -fPIC,$(USER_CFLAGS)) -fpie $(DEPFLAGS) -c $< -o $@

$(MSVCRT_ELF): $(BUILD_DIR)/base/subsys/msvcrt_pe64.o tools/msvcrt_amd64.ld
	$(LD) -m elf_x86_64 -T tools/msvcrt_amd64.ld -nostdlib $< -o $@

$(MSVCRT_BIN): $(MSVCRT_ELF)
	$(OBJCOPY) -O binary $< $@

$(MSVCRT_DLL): $(MSVCRT_ELF) $(MSVCRT_BIN) base/subsys/contracts/msvcrt.exports.json tools/mkpe64_dll.py
	python3 tools/mkpe64_dll.py --contract base/subsys/contracts/msvcrt.exports.json $(MSVCRT_ELF) $(MSVCRT_BIN) $(MSVCRT_DLL)

$(BUILD_DIR)/base/subsys/user32_pe64.o: base/subsys/user32_pe64.c
	@mkdir -p $(dir $@)
	$(CC) $(filter-out -fPIC,$(USER_CFLAGS)) -fpie $(DEPFLAGS) -c $< -o $@

$(USER32_ELF): $(BUILD_DIR)/base/subsys/user32_pe64.o tools/user32_amd64.ld
	$(LD) -m elf_x86_64 -T tools/user32_amd64.ld -nostdlib $< -o $@

$(USER32_BIN): $(USER32_ELF)
	$(OBJCOPY) -O binary $< $@

$(USER32_DLL): $(USER32_ELF) $(USER32_BIN) base/subsys/contracts/user32.exports.json tools/mkpe64_dll.py
	python3 tools/mkpe64_dll.py --contract base/subsys/contracts/user32.exports.json $(USER32_ELF) $(USER32_BIN) $(USER32_DLL)

$(BUILD_DIR)/base/subsys/gdi32_pe64.o: base/subsys/gdi32_pe64.c
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) $(DEPFLAGS) -c $< -o $@

$(GDI32_ELF): $(BUILD_DIR)/base/subsys/gdi32_pe64.o tools/gdi32_amd64.ld
	$(LD) -m elf_x86_64 -T tools/gdi32_amd64.ld -nostdlib $< -o $@

$(GDI32_BIN): $(GDI32_ELF)
	$(OBJCOPY) -O binary $< $@

$(GDI32_DLL): $(GDI32_ELF) $(GDI32_BIN) base/subsys/contracts/gdi32.exports.json tools/mkpe64_dll.py
	python3 tools/mkpe64_dll.py --contract base/subsys/contracts/gdi32.exports.json $(GDI32_ELF) $(GDI32_BIN) $(GDI32_DLL)

$(XXD_EXE): $(XXD_SRC)
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -DWIN32 -Wl,--no-insert-timestamp $< -o $@
	@echo "[M16] Exercised PE32+ imports for unmodified XXD.EXE:"
	x86_64-w64-mingw32-objdump -p $@ | awk '/DLL Name:/ || /^[[:space:]]+[0-9a-fA-F]+[[:space:]]+[0-9a-fA-F]+[[:space:]]+[^0-9]/' || true

$(MINIGZIP_EXE): $(ZLIB_SRCS)
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -s -DNDEBUG -DWIN32 -Wl,--no-insert-timestamp -I$(ZLIB_DIR) $(ZLIB_SRCS) -o $@
	@echo "[M27] Exercised PE32+ imports for unmodified MINIGZIP.EXE (zlib v1.3.2):"
	x86_64-w64-mingw32-objdump -p $@ | awk '/DLL Name:/ || /^[[:space:]]+[0-9a-fA-F]+[[:space:]]+[0-9a-fA-F]+[[:space:]]+[^0-9]/' || true

$(MD2HTML_EXE): $(MD4C_SRCS)
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -s -DNDEBUG -DMD4C_USE_UTF8 -DMD_VERSION_MAJOR=0 -DMD_VERSION_MINOR=6 -DMD_VERSION_RELEASE=0 -Wl,--no-insert-timestamp -I$(MD4C_DIR)/src -I$(MD4C_DIR)/md2html $(MD4C_SRCS) -o $@
	@echo "[M27] Exercised PE32+ imports for unmodified MD2HTML.EXE (md4c v0.6.0):"
	x86_64-w64-mingw32-objdump -p $@ | awk '/DLL Name:/ || /^[[:space:]]+[0-9a-fA-F]+[[:space:]]+[0-9a-fA-F]+[[:space:]]+[^0-9]/' || true

$(EXTCKSUM_EXE): apps/ext_compat/ext_cksum.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -Wall -Wextra $< -o $@
	x86_64-w64-mingw32-objdump -p $@ | grep -E 'DLL Name:|^[[:space:]]+[0-9a-fA-F]+[[:space:]]+[0-9a-fA-F]+[[:space:]]+[A-Za-z_]' || true

$(EXTMOD_DLL): apps/ext_compat/ext_mod.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -shared -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e DllMain -Wl,--image-base,0x190000000 $< -lkernel32 -o $@

$(EXTFAIL_DLL): apps/ext_compat/ext_fail.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -shared -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e DllMain -Wl,--image-base,0x192000000 $< -o $@

$(EXTM12_EXE): apps/ext_compat/ext_m12.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e mainCRTStartup -Wl,--subsystem,console -Wl,--image-base,0x140000000 $< -lkernel32 -o $@

$(EXTM17A_DLL): apps/ext_compat/ext_m17a.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -shared -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e DllMain -Wl,--image-base,0x194000000 $< -o $@

$(EXTM17F_DLL): apps/ext_compat/ext_m17f.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -shared -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e DllMain -Wl,--image-base,0x196000000 $< -o $@

$(SHLWAPI_DLL): apps/ext_compat/shlwapi_m38.c lib/apex_compat/wine_dll_m38.c public/include/apex_wine_m38.h
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -Ipublic/include -shared -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e DllMain -Wl,--image-base,0x198000000 $< -o $@

$(VERSION_DLL): apps/ext_compat/version_m38.c lib/apex_compat/wine_dll_m38.c public/include/apex_wine_m38.h
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -Ipublic/include -shared -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e DllMain -Wl,--image-base,0x19A000000 $< -o $@

$(QWINDOWS_DLL): apps/ext_compat/qwindows_m39.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -shared -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e DllMain -Wl,--image-base,0x19C000000 $< -o $@

$(APEXQT_EXE): apps/ext_compat/apexqt_m39.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -std=c11 -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e WinMainCRTStartup -Wl,--subsystem,windows -Wl,--image-base,0x140000000 -Wl,--no-insert-timestamp $< -lkernel32 -luser32 -lgdi32 -o $@

$(EXTM17_EXE): apps/ext_compat/ext_m17.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e mainCRTStartup -Wl,--subsystem,console -Wl,--image-base,0x140000000 $< -lkernel32 -o $@

$(EXTM18_EXE): apps/ext_compat/ext_m18.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e mainCRTStartup -Wl,--subsystem,console -Wl,--image-base,0x140000000 $< -lkernel32 -o $@

$(EXTM19C_EXE): apps/ext_compat/ext_m19c.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e mainCRTStartup -Wl,--subsystem,console -Wl,--image-base,0x140000000 $< -lkernel32 -o $@

$(EXTM19_EXE): apps/ext_compat/ext_m19.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e mainCRTStartup -Wl,--subsystem,console -Wl,--image-base,0x140000000 $< -lkernel32 -o $@

$(EXTM20_EXE): apps/ext_compat/ext_m20.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e WinMainCRTStartup -Wl,--subsystem,windows -Wl,--image-base,0x140000000 $< -lkernel32 -luser32 -lgdi32 -o $@

$(EXTM21_EXE): apps/ext_compat/ext_m21.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -std=c11 -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e WinMainCRTStartup -Wl,--subsystem,windows -Wl,--image-base,0x140000000 $< -lkernel32 -luser32 -lgdi32 -o $@

$(EXTM23_EXE): apps/ext_compat/ext_m23.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -std=c11 -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e WinMainCRTStartup -Wl,--subsystem,windows -Wl,--image-base,0x140000000 $< -lkernel32 -luser32 -lgdi32 -o $@

$(EXTM24C_EXE): apps/ext_compat/ext_m24c.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -Wall -Wextra $< -o $@

$(EXTM24_EXE): apps/ext_compat/ext_m24.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -std=c11 -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e mainCRTStartup -Wl,--subsystem,console -Wl,--image-base,0x140000000 $< -lkernel32 -o $@

$(EXTM25C_EXE): apps/ext_compat/ext_m25c.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -Wall -Wextra $< -o $@

$(EXTM25_EXE): apps/ext_compat/ext_m25.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -std=c11 -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e mainCRTStartup -Wl,--subsystem,console -Wl,--image-base,0x140000000 $< -lkernel32 -o $@

$(EXTM26_EXE): apps/ext_compat/ext_m26.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -std=c11 -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e WinMainCRTStartup -Wl,--subsystem,windows -Wl,--image-base,0x140000000 $< -lkernel32 -luser32 -lgdi32 -o $@

$(EXTM27_EXE): apps/ext_compat/ext_m27.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -std=c11 -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e mainCRTStartup -Wl,--subsystem,console -Wl,--image-base,0x140000000 $< -lkernel32 -o $@

$(EXTM28_EXE): apps/ext_compat/ext_m28.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -std=c11 -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e WinMainCRTStartup -Wl,--subsystem,windows -Wl,--image-base,0x140000000 $< -lkernel32 -luser32 -lgdi32 -o $@

$(EXTM29L_EXE): apps/ext_compat/ext_m29l.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -std=c11 -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e mainCRTStartup -Wl,--subsystem,console -Wl,--image-base,0x140000000 $< -lkernel32 -luser32 -lgdi32 -o $@

$(EXTM29_EXE): apps/ext_compat/ext_m29.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -std=c11 -nostdlib -fno-builtin -fno-asynchronous-unwind-tables -e mainCRTStartup -Wl,--subsystem,console -Wl,--image-base,0x140000000 $< -lkernel32 -luser32 -lgdi32 -o $@

$(EXTHELLO_EXE): apps/ext_compat/ext_hello.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -nostdlib -fno-asynchronous-unwind-tables -e mainCRTStartup -Wl,--subsystem,console -Wl,--image-base,0x140000000 $< -lkernel32 -o $@
	x86_64-w64-mingw32-objdump -p $@ | grep -E 'DLL Name|GetStdHandle|WriteConsoleA|SetLastError|GetLastError|GetTickCount64|ExitProcess'


# M60.5 Unified Declarative Staging: M53-M58 PE64 DLLs & Ring 3 Apps
WS2_32_DLL   := $(BUILD_DIR)/WS2_32.DLL
IPHLPAPI_DLL := $(BUILD_DIR)/IPHLPAPI.DLL
SHELL32_DLL  := $(BUILD_DIR)/SHELL32.DLL
BCRYPT_DLL   := $(BUILD_DIR)/BCRYPT.DLL
CRYPT32_DLL  := $(BUILD_DIR)/CRYPT32.DLL
NTDLL_DLL    := $(BUILD_DIR)/NTDLL.DLL
ADVAPI32_DLL := $(BUILD_DIR)/ADVAPI32.DLL
M58_CMD_EXE  := $(BUILD_DIR)/CMD.EXE
APEXEXP_EXE  := $(BUILD_DIR)/APEXEXP.EXE
APEXTMGR_EXE := $(BUILD_DIR)/APEXTMGR.EXE
APEXWEB_EXE  := $(BUILD_DIR)/APEXWEB.EXE
DISKPART_EXE    := $(BUILD_DIR)/DISKPART.EXE
WINLOGON_EXE    := $(BUILD_DIR)/WINLOGON.EXE
PARAGONDESK_EXE := $(BUILD_DIR)/PARAGONDESK.EXE

M52_M59_UNIFIED_DLLS := $(WS2_32_DLL) $(IPHLPAPI_DLL) $(SHELL32_DLL) $(BCRYPT_DLL) $(CRYPT32_DLL) $(NTDLL_DLL) $(ADVAPI32_DLL)
M52_M59_UNIFIED_APPS := $(M58_CMD_EXE) $(APEXEXP_EXE) $(APEXTMGR_EXE) $(APEXWEB_EXE) $(DISKPART_EXE) $(WINLOGON_EXE) $(PARAGONDESK_EXE)

$(WS2_32_DLL): base/subsys/ws2_32_pe64.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -shared -nostdlib -fno-builtin -e DllMain -Wl,--image-base,0x1A4000000,--out-implib,$(BUILD_DIR)/libws2_32_apex.a $< -o $@

$(IPHLPAPI_DLL): base/subsys/iphlpapi_pe64.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -shared -nostdlib -fno-builtin -e DllMain -Wl,--image-base,0x1A5000000,--out-implib,$(BUILD_DIR)/libiphlpapi_apex.a $< -o $@

$(SHELL32_DLL): base/subsys/shell32_pe64.c base/subsys/contracts/shell32.exports.json
	@mkdir -p $(dir $@)
	python3 tools/gen_mingw_def.py base/subsys/contracts/shell32.exports.json $(BUILD_DIR)/shell32_m67.def
	x86_64-w64-mingw32-gcc -O2 -shared -nostdlib -fno-builtin -Wl,-e,DllMain -Wl,--image-base,0x1A6000000,--out-implib,$(BUILD_DIR)/libshell32_apex.a $< $(BUILD_DIR)/shell32_m67.def -lkernel32 -o $@

$(BCRYPT_DLL): base/subsys/bcrypt_pe64.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -shared -nostdlib -fno-builtin -Wl,-e,DllMain -Wl,--image-base,0x1A7000000,--out-implib,$(BUILD_DIR)/libbcrypt_apex.a $< -lkernel32 -o $@

$(CRYPT32_DLL): base/subsys/crypt32_pe64.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -shared -nostdlib -fno-builtin -Wl,-e,DllMain -Wl,--image-base,0x1A8000000,--out-implib,$(BUILD_DIR)/libcrypt32_apex.a $< -lkernel32 -o $@

$(NTDLL_DLL): base/subsys/ntdll_pe64.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -shared -nostdlib -fno-builtin -Wl,-e,DllMain -Wl,--image-base,0x1A9000000,--out-implib,$(BUILD_DIR)/libntdll_apex.a $< -lkernel32 -o $@

$(ADVAPI32_DLL): base/subsys/advapi32_pe64.c base/subsys/contracts/advapi32.exports.json
	@mkdir -p $(dir $@)
	python3 tools/gen_mingw_def.py base/subsys/contracts/advapi32.exports.json $(BUILD_DIR)/advapi32_m67.def
	x86_64-w64-mingw32-gcc -O2 -shared -nostdlib -fno-builtin -Wl,-e,DllMain -Wl,--image-base,0x1AA000000,--out-implib,$(BUILD_DIR)/libadvapi32_apex.a $< $(BUILD_DIR)/advapi32_m67.def -o $@

$(M58_CMD_EXE): apps/cmd/apex_cmd.c $(IPHLPAPI_DLL)
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -nostdlib -fno-builtin -mno-stack-arg-probe -Wl,-e,mainCRTStartup -Wl,--subsystem,console $< $(BUILD_DIR)/libiphlpapi_apex.a -lkernel32 -o $@

$(APEXEXP_EXE): apps/explorer/apex_explorer.c $(SHELL32_DLL)
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -nostdlib -fno-builtin -Wl,-e,mainCRTStartup -Wl,--subsystem,console $< -L$(BUILD_DIR) -lshell32_apex -luser32 -lkernel32 -o $@

$(APEXTMGR_EXE): apps/taskmgr/apex_taskmgr.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -nostdlib -fno-builtin -Wl,-e,mainCRTStartup -Wl,--subsystem,console $< -luser32 -lkernel32 -o $@

$(DISKPART_EXE): apps/diskpart/diskpart.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -nostdlib -fno-builtin -mno-stack-arg-probe -Wl,-e,mainCRTStartup -Wl,--subsystem,console $< -lkernel32 -o $@

$(APEXWEB_EXE): apps/browser/apex_web.c $(WS2_32_DLL) $(BCRYPT_DLL)
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -nostdlib -fno-builtin -Wl,-e,mainCRTStartup -Wl,--subsystem,console $< $(BUILD_DIR)/libws2_32_apex.a $(BUILD_DIR)/libbcrypt_apex.a -luser32 -lkernel32 -o $@

$(WINLOGON_EXE): apps/winlogon/winlogon.c
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -nostdlib -fno-builtin -mno-stack-arg-probe -Wl,-e,mainCRTStartup -Wl,--subsystem,console $< -lkernel32 -o $@

$(PARAGONDESK_EXE): apps/desktop/paragondesk.c $(USER32_DLL) $(SHELL32_DLL)
	@mkdir -p $(dir $@)
	x86_64-w64-mingw32-gcc -O2 -nostdlib -fno-builtin -mno-stack-arg-probe -Wl,-e,mainCRTStartup -Wl,--subsystem,console $< -lkernel32 -o $@

$(DISK_IMG): $(NATIVE_EXE) $(SYSTEM_HIV) $(CMD_EXE) $(GUI_EXE) $(KERNEL32_DLL) $(MSVCRT_DLL) $(USER32_DLL) $(GDI32_DLL) $(WIN32HEL_EXE) $(M13_FIXTURE) $(M16_FIXTURE) $(M27_DOC_FIX) $(M27_DATA_FIX) $(M27_BAD_FIX) $(if $(HAVE_MINGW64),$(M52_M59_UNIFIED_DLLS) $(M52_M59_UNIFIED_APPS) $(EXTHELLO_EXE) $(EXTMOD_DLL) $(EXTFAIL_DLL) $(EXTM12_EXE) $(EXTM17A_DLL) $(EXTM17F_DLL) $(SHLWAPI_DLL) $(VERSION_DLL) $(QWINDOWS_DLL) $(APEXQT_EXE) $(EXTM17_EXE) $(EXTM18_EXE) $(EXTM19_EXE) $(EXTM19C_EXE) $(EXTM20_EXE) $(EXTM21_EXE) $(EXTM23_EXE) $(EXTM24_EXE) $(EXTM24C_EXE) $(EXTM25_EXE) $(EXTM25C_EXE) $(EXTM26_EXE) $(EXTM27_EXE) $(EXTM28_EXE) $(EXTM29_EXE) $(EXTM29L_EXE) $(EXTCKSUM_EXE) $(if $(HAVE_XXD_SRC),$(XXD_EXE),) $(if $(HAVE_ZLIB_SRC),$(MINIGZIP_EXE),) $(if $(HAVE_MD4C_SRC),$(MD2HTML_EXE),),) $(FONTS_PAK) $(ICONS_PAK) tools/mkdisk.py
	python3 tools/mkdisk.py $(NATIVE_EXE) $(SYSTEM_HIV) $(DISK_IMG) $(if $(HAVE_MINGW64),$(M58_CMD_EXE),$(CMD_EXE)) $(GUI_EXE) --fonts-pak $(FONTS_PAK) --icons-pak $(ICONS_PAK) --extra KERNEL32.DLL=$(KERNEL32_DLL) --extra MSVCRT.DLL=$(MSVCRT_DLL) --extra USER32.DLL=$(USER32_DLL) --extra GDI32.DLL=$(GDI32_DLL) --extra WIN32HEL.EXE=$(WIN32HEL_EXE) --extra M13FIX.TXT=$(M13_FIXTURE) --extra M16FIX.TXT=$(M16_FIXTURE) --extra M27DOC.MD=$(M27_DOC_FIX) --extra M27DATA.BIN=$(M27_DATA_FIX) --extra M27BAD.GZ=$(M27_BAD_FIX) $(if $(HAVE_MINGW64),--extra WS2_32.DLL=$(WS2_32_DLL) --extra IPHLPAPI.DLL=$(IPHLPAPI_DLL) --extra SHELL32.DLL=$(SHELL32_DLL) --extra BCRYPT.DLL=$(BCRYPT_DLL) --extra CRYPT32.DLL=$(CRYPT32_DLL) --extra NTDLL.DLL=$(NTDLL_DLL) --extra ADVAPI32.DLL=$(ADVAPI32_DLL) --extra APEXEXP.EXE=$(APEXEXP_EXE) --extra APEXTMGR.EXE=$(APEXTMGR_EXE) --extra APEXWEB.EXE=$(APEXWEB_EXE) --extra DISKPART.EXE=$(DISKPART_EXE) --extra WINLOGON.EXE=$(WINLOGON_EXE) --extra PARAGONDESK.EXE=$(PARAGONDESK_EXE) --extra EXTHELLO.EXE=$(EXTHELLO_EXE) --extra EXTMOD.DLL=$(EXTMOD_DLL) --extra EXTFAIL.DLL=$(EXTFAIL_DLL) --extra EXTM12.EXE=$(EXTM12_EXE) --extra EXTM17A.DLL=$(EXTM17A_DLL) --extra EXTM17F.DLL=$(EXTM17F_DLL) --extra SHLWAPI.DLL=$(SHLWAPI_DLL) --extra VERSION.DLL=$(VERSION_DLL) --extra QWINDOWS.DLL=$(QWINDOWS_DLL) --extra APEXQT.EXE=$(APEXQT_EXE) --extra EXTM17.EXE=$(EXTM17_EXE) --extra EXTM18.EXE=$(EXTM18_EXE) --extra EXTM19.EXE=$(EXTM19_EXE) --extra EXTM19C.EXE=$(EXTM19C_EXE) --extra EXTM20.EXE=$(EXTM20_EXE) --extra EXTM21.EXE=$(EXTM21_EXE) --extra EXTM23.EXE=$(EXTM23_EXE) --extra EXTM24.EXE=$(EXTM24_EXE) --extra EXTM24C.EXE=$(EXTM24C_EXE) --extra EXTM25.EXE=$(EXTM25_EXE) --extra EXTM25C.EXE=$(EXTM25C_EXE) --extra EXTM26.EXE=$(EXTM26_EXE) --extra EXTM27.EXE=$(EXTM27_EXE) --extra EXTM28.EXE=$(EXTM28_EXE) --extra EXTM29.EXE=$(EXTM29_EXE) --extra EXTM29L.EXE=$(EXTM29L_EXE) --extra EXTCKSUM.EXE=$(EXTCKSUM_EXE) $(if $(HAVE_XXD_SRC),--extra XXD.EXE=$(XXD_EXE),) $(if $(HAVE_ZLIB_SRC),--extra MINIGZIP.EXE=$(MINIGZIP_EXE),) $(if $(HAVE_MD4C_SRC),--extra MD2HTML.EXE=$(MD2HTML_EXE),),)
	$(if $(HAVE_MINGW64),python3 tools/check_pe64_imports.py $(BUILD_DIR) $(EXTM20_EXE) $(EXTM21_EXE) $(EXTM23_EXE) $(EXTM24_EXE) $(EXTM24C_EXE) $(EXTM25_EXE) $(EXTM25C_EXE) $(EXTM26_EXE) $(EXTM27_EXE) $(EXTM28_EXE) $(EXTM29_EXE) $(EXTM29L_EXE) $(if $(HAVE_XXD_SRC),$(XXD_EXE),) $(if $(HAVE_ZLIB_SRC),$(MINIGZIP_EXE),) $(if $(HAVE_MD4C_SRC),$(MD2HTML_EXE),),)
	@echo "[AMD64 STAGE 2 OK] Mastered 16 MiB FAT32 Disk Image (NATIVE+CMD+GUIAPP+KERNEL32.DLL+WIN32HEL.EXE): $(DISK_IMG)"

$(BUILD_DIR)/%.o: %.S
	@mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) $< -o $@

$(BUILD_DIR)/base/ntos/init/main64.o: base/ntos/init/main64.c $(NATIVE_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(DEPFLAGS) -DAPEX_BUILD_ID=\"$(APEX_BUILD_ID)\" -c $< -o $@

$(BUILD_DIR)/third_party/imported/ros-null-drv/null.o: third_party/imported/ros-null-drv/null.c public/include/ddk/wdm.h public/include/apex_drv.h
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(DEPFLAGS) -fshort-wchar -Ipublic/include/ddk -DDriverEntry=RosNullDriverEntry -Wno-unused-parameter -c $< -o $@

$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) $(DEPFLAGS) -c $< -o $@

$(KERNEL): $(OBJS) tools/apex_amd64.ld
	$(LD) $(LDFLAGS) $(OBJS) -o $@
	@echo "[AMD64 STAGE 2 OK] Linked $(KERNEL)"

AMD64_DEPS := $(patsubst %.c,$(BUILD_DIR)/%.d,$(C_SRCS)) \
    $(addprefix $(BUILD_DIR)/,ntdll_stubs.d user32_stubs.d kernel32_stubs.d gdi32_stubs.d advapi32_stubs.d ws2_32_stubs.d) \
    $(BUILD_DIR)/base/ntdll/ntdll_native64.d \
    $(BUILD_DIR)/base/cmd/cmd64.d \
    $(BUILD_DIR)/base/guiapp/guiapp64.d \
    $(BUILD_DIR)/base/subsys/kernel32_pe64.d \
    $(BUILD_DIR)/base/subsys/win32hello64.d \
    $(BUILD_DIR)/base/subsys/msvcrt_pe64.d \
    $(BUILD_DIR)/base/subsys/user32_pe64.d \
    $(BUILD_DIR)/base/subsys/gdi32_pe64.d \
    $(BUILD_DIR)/base/ntdll/preempt64_test.d
-include $(AMD64_DEPS)

else
KERNEL     := $(BUILD_DIR)/apex_krnl.elf
NATIVE_ELF := $(BUILD_DIR)/native_hello.elf
NATIVE_BIN := $(BUILD_DIR)/native_hello.bin
NATIVE_EXE := $(BUILD_DIR)/native_hello.exe
NATIVE_HDR := $(GEN_DIR)/native_pe_image.h
SYSTEM_HIV := $(BUILD_DIR)/SYSTEM.HIV
TJF_IMG    := $(BUILD_DIR)/apex_tjf.img
DISK_IMG   := $(BUILD_DIR)/apex_disk.img

ASM_SRCS := \
    base/boot/boot.S \
    base/ntos/ke/gdt_flush.S \
    base/ntos/ke/isr.S \
    base/ntos/ke/usermode.S \
    lib/apex_seh/seh32_asm.S

C_SRCS := \
    lib/apex_cmlib/cmlib.c \
    lib/apex_tjflib/tjflib.c \
    lib/apex_seh/seh.c \
    lib/apex_test/apex_test.c \
    lib/apex_ldr/ldr.c \
    lib/apex_k32/k32.c \
    lib/apex_win32/win32_subsys.c \
    lib/apex_compat/compat_net_reg.c \
    base/boot/loader_block.c \
    base/hal/hal_serial.c \
    base/hal/hal_pic.c \
    base/hal/hal_pit.c \
    base/ntos/ke/gdt.c \
    base/ntos/ke/idt.c \
    base/ntos/ke/ssdt.c \
    base/ntos/ke/sched.c \
    base/ntos/mm/pfn.c \
    base/ntos/mm/vmm.c \
    base/ntos/mm/pe.c \
    base/ntos/ob/ob.c \
    base/ntos/ps/ps.c \
    base/ntos/io/io.c \
    base/ntos/cm/cm.c \
    base/ntos/lpc/lpc.c \
    base/ntos/se/se.c \
    base/ntos/se/eventlog.c \
    drivers/storage/ata_pio.c \
    drivers/storage/scsi_core.c \
    drivers/storage/atapi.c \
    drivers/fs/fat32.c \
    drivers/fs/iso9660.c \
    drivers/fs/tjf.c \
    drivers/acpi/acpi_pm.c \
    base/setup/setup_sif.c \
    base/setup/oobe_gui.c \
    base/setup/installer_logo.c \
    base/boot/multiboot2.c \
    drivers/video/gop_fb.c \
    drivers/video/bga_fb.c \
    drivers/input/ps2_input.c \
    windows/core/win32k.c \
    windows/core/font.c \
    windows/core/icon.c \
    windows/core/theme.c \
    windows/core/wallpaper.c \
    windows/core/splash.c \
    shell/desktop.c \
    apps/settings_app.c \
    apps/explorer_app.c \
    apps/productivity_apps.c \
    apps/browser_app.c \
    apps/media_player_app.c \
    apps/games_app.c \
    apps/foss_suite_app.c \
    apps/clock_app.c \
    net/ndis/ndis.c \
    net/tcpip/tcpip.c \
    com/com_abi.c \
    termsrv/session.c \
    base/ntos/init/main.c

OBJS := $(patsubst %.S,$(BUILD_DIR)/%.o,$(ASM_SRCS)) \
        $(patsubst %.c,$(BUILD_DIR)/%.o,$(C_SRCS))

all: host-tools $(SPEC_ARTIFACTS) $(FONTS_PAK) $(ICONS_PAK) $(KERNEL) $(DISK_IMG) $(TJF_IMG)

$(BUILD_DIR)/base/ntdll/ntdll_native.o: base/ntdll/ntdll_native.c
	@mkdir -p $(dir $@)
	$(CC) $(USER_CFLAGS) -c $< -o $@

$(NATIVE_ELF): $(BUILD_DIR)/base/ntdll/ntdll_native.o tools/native_i386.ld
	$(LD) $(USER_LD) $< -o $@

$(NATIVE_BIN): $(NATIVE_ELF)
	$(OBJCOPY) -O binary $< $@

$(NATIVE_HDR) $(NATIVE_EXE): $(NATIVE_BIN) tools/mkpe32.py
	python3 tools/mkpe32.py $(NATIVE_BIN) $(NATIVE_EXE) $(NATIVE_HDR)
	@echo "[I386 STAGE 2 OK] Generated PE32 Native image: $(NATIVE_EXE)"

$(SYSTEM_HIV): mergedcomponents/hivesys.inf $(HOST_MKHIVE)
	@mkdir -p $(dir $@)
	$(HOST_MKHIVE) mergedcomponents/hivesys.inf $(SYSTEM_HIV) --verify

$(TJF_IMG): $(HOST_TJFUTIL)
	@mkdir -p $(dir $@)
	$(HOST_TJFUTIL) --format $(TJF_IMG)

$(DISK_IMG): $(NATIVE_EXE) $(SYSTEM_HIV) $(FONTS_PAK) $(ICONS_PAK) tools/mkdisk.py
	python3 tools/mkdisk.py $(NATIVE_EXE) $(SYSTEM_HIV) $(DISK_IMG) --fonts-pak $(FONTS_PAK) --icons-pak $(ICONS_PAK)
	@echo "[I386 STAGE 2 OK] Mastered 16 MiB FAT32 Disk Image (NATIVE+FOSS): $(DISK_IMG)"

$(BUILD_DIR)/%.o: %.S
	@mkdir -p $(dir $@)
	$(AS) $(ASFLAGS) $< -o $@

$(BUILD_DIR)/base/ntos/init/main.o: base/ntos/init/main.c $(NATIVE_HDR)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD_DIR)/%.o: %.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -c $< -o $@

$(KERNEL): $(OBJS) tools/apex_i386.ld
	$(LD) $(LDFLAGS) $(OBJS) -o $@
	@echo "[I386 STAGE 2 OK] Linked $(KERNEL)"
endif

clean:
	rm -rf build


$(GEN_DIR)/preempt64_test_image.h: base/ntdll/preempt64_test.c tools/native_amd64.ld
	@mkdir -p $(BUILD_DIR)/base/ntdll $(GEN_DIR)
	$(CC) $(USER_CFLAGS) -MMD -MP -MF $(BUILD_DIR)/base/ntdll/preempt64_test.d -MT $@ -c base/ntdll/preempt64_test.c -o $(BUILD_DIR)/base/ntdll/preempt64_test.o
	$(LD) -m elf_x86_64 -T tools/native_amd64.ld -nostdlib $(BUILD_DIR)/base/ntdll/preempt64_test.o -o $(BUILD_DIR)/preempt64_test.elf
	objcopy -O binary $(BUILD_DIR)/preempt64_test.elf $(BUILD_DIR)/preempt64_test.bin
	python3 -c "import pathlib; b=pathlib.Path('$(BUILD_DIR)/preempt64_test.bin').read_bytes(); pathlib.Path('$@').write_text('static const uint8_t g_Preempt64TestBin[] = {' + ','.join(str(x) for x in b) + '};\n')"
	@echo "[AMD64 STAGE 2 OK] Generated Ring 3 Preemption Test Binary: $@"

$(BUILD_DIR)/base/ntos/init/main64.o: $(GEN_DIR)/preempt64_test_image.h
