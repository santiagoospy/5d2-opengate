MODEL = 5D2
FW_VERSION = 212

TOP_DIR = ../..

AUTOEXEC_BASE = 0x800000
FIR_BASE = 0x800120

FIRMWARE_ID	= 0x80000218

MAIN_FIRMWARE_ADDR = 0xFF810000
PLATFORM_ARCH = armv5te
ML_BOOT_OBJ = boot-d45.o

# DryOSmemory map
# RESTARTSTART is selected to be just above the end of the bss
#
RESTARTSTART = 0x4E000

# 5D2 OpenGate: no module loader / TCC, open gate is built into the core
override CONFIG_MODULES = n
override CONFIG_TCC = n
ML_ZIP_MINIMAL = y

ML_SRC_EXTRA_OBJS = $(BUILD_DIR)/afma.o $(BUILD_DIR)/asm.o $(BUILD_DIR)/opengate.o $(BUILD_DIR)/photolook.o

include ../Makefile
.DEFAULT_GOAL := $(BUILD_DIR)/cam_complete
