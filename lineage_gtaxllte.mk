#
# SPDX-FileCopyrightText: 2026 Davide Palma
# SPDX-License-Identifier: Apache-2.0
#

# The LTE model shares nearly everything with the Wi-Fi one (SM-T580): its tree
# leaves out Broadcom's GPS and other closed files when it sees this
GTAXL_VARIANT := lte

# Inherit from those products. Most specific first.
$(call inherit-product, $(SRC_TARGET_DIR)/product/core_64_bit_only.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/full_base_telephony.mk)
$(call inherit-product, $(SRC_TARGET_DIR)/product/non_ab_device.mk)

# Inherit some common Lineage stuff.
$(call inherit-product, vendor/lineage/config/common_full_tablet.mk)

# Inherit from device
$(call inherit-product, device/samsung/gtaxllte/device.mk)

PRODUCT_NAME := lineage_gtaxllte
PRODUCT_DEVICE := gtaxllte
PRODUCT_BRAND := samsung
PRODUCT_MANUFACTURER := Samsung
# The model code, as on stock: Google's device catalogue is keyed on it
PRODUCT_MODEL := SM-T585
