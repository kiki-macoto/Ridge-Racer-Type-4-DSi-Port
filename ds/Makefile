NAME		:= rr4ds
GAME_TITLE	:= RR4 DS
GAME_SUBTITLE	:= Recompiled build
GAME_AUTHOR	:= personal

SOURCEDIRS	:= source
NITROFSDIR	:= nitrofs
# data/logo.bin: the boot logo (tools/logo.ps1; rt/logo.c), optional
BINDIRS		:= data

# DSI=1: DSi mode, 16 MB main RAM (BlocksDS dsi_arm9.specs) -> rr4ds_dsi.nds.
# Runs on a DSi / 3DS in DSi mode, or tools/melonDS-dsi (your own console's dumps in sys/).
ifeq ($(DSI),1)
NAME		:= rr4ds_dsi
SPECS		:= $(BLOCKSDS)/sys/crts/dsi_arm9.specs
override DEFINES	+= -DRR_DSI
# the bottom-screen settings panel's knobs (rt/panel.c): track distance (FARCAP), car distance (LITE)
override DEFINES	+= -DLITE -DFARCAP=64
# NWRAM=1 (default; NWRAM=0 for main RAM only): hot code (RR_PIN functions) linked to run from DSi
# NWRAM (rt/nwram.c, ld/rr4_arm9.ld: BlocksDS's ds_arm9.ld with a .nwram section added).
# override: a DEFINES=... on the command line no longer drops it (it did: docs/NOTES.md 2026-12-02)
NWRAM		?= 1
ifeq ($(NWRAM),1)
SPECS		:= ld/rr4_dsi_arm9.specs
override DEFINES	+= -DRR_NWRAM
endif
endif

# PROF=1: time spent in GPU / GTE / lookups / interrupts, shown on the status (rt/rr.h).
ifeq ($(PROF),1)
DEFINES		+= -DRR_PROF
endif

# GTE_BENCH=1: print the cost of each GTE command at start-up (rt/gte.c).
ifeq ($(GTE_BENCH),1)
DEFINES		+= -DGTE_BENCH
endif

# MODEL_CHECK=1: compare the native model routine with the recompiled original on every call
# (rt/model.c; needs `keep` on its line in tools/hooks.txt).
ifeq ($(MODEL_CHECK),1)
DEFINES		+= -DMODEL_CHECK
endif
# NOGX=1: experiment, no geometry commands sent (rt/gpu.c).
ifeq ($(NOGX),1)
DEFINES		+= -DGPU_NOGX
endif

# Own ARM7 binary (arm7/source, Makefile.arm7): system services as the default core.
ARM7ELF		:= build/arm7.elf

include $(BLOCKSDS)/sys/default_makefiles/rom_arm9/Makefile

.PHONY: FORCE
FORCE:
# (a recipe of its own: make looks at the file again after it, so the ROM follows ARM7 changes)
$(ARM7ELF): FORCE
	$(V)+$(MAKE) -f Makefile.arm7 --no-print-directory
$(ROM): $(ARM7ELF)
