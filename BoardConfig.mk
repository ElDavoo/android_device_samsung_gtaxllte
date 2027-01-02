#
# SPDX-FileCopyrightText: 2026 Davide Palma
# SPDX-License-Identifier: Apache-2.0
#

GTAXL_VARIANT := lte
include device/samsung/gtaxlwifi/BoardConfig.mk

# Kernel: the same tree with the modem, the GNSS core and the LTE model's
# device tree
GTAXL_DTB_NAME := exynos7870-gtaxllte
TARGET_KERNEL_CONFIG_EXT += device/samsung/gtaxllte/configs/kernel/lte.config

# The vibration motor, which the Wi-Fi model lacks: its driver is built next to
# the kernel, not into it. ueventd loads it (alias of the charger chip)
TARGET_KERNEL_EXT_MODULE_ROOT := device/samsung/gtaxllte/kmod
TARGET_KERNEL_EXT_MODULES := vibrator:kbuild
# Since Linux 6.13 such a module is compiled next to its source, which the build
# mounts read-only: MO= sends the files to out/ instead
TARGET_KERNEL_ADDITIONAL_FLAGS += MO=$(abspath $(OUT_DIR))/target/product/gtaxllte/obj/KERNEL_EXT_MODULES

# The recovery of the Wi-Fi model may install this, too
TARGET_OTA_ASSERT_DEVICE := gtaxllte,gtaxlwifi

# SELinux
BOARD_VENDOR_SEPOLICY_DIRS += device/samsung/gtaxllte/sepolicy/vendor

# VINTF: the LTE service brings its own fragment, and there is no Widevine
DEVICE_MANIFEST_FILE := device/samsung/gtaxllte/configs/manifest.xml
# shannond's IMS HAL is not in any AOSP matrix: the device adds it
DEVICE_FRAMEWORK_COMPATIBILITY_MATRIX_FILE := device/samsung/gtaxllte/configs/vintf/compatibility_matrix.device.xml
