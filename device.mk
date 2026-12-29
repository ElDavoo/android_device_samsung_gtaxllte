#
# SPDX-FileCopyrightText: 2026 Davide Palma
# SPDX-License-Identifier: Apache-2.0
#

LTE_PATH := device/samsung/gtaxllte

$(call inherit-product, device/samsung/gtaxlwifi/device.mk)

PRODUCT_SOONG_NAMESPACES += $(LTE_PATH)

# Audio: TinyHAL opens /vendor/etc/audio.<ro.product.vendor.device>.xml
PRODUCT_COPY_FILES += \
    $(LTE_PATH)/configs/audio/audio.gtaxllte.xml:$(TARGET_COPY_OUT_VENDOR)/etc/audio.gtaxllte.xml

# GPS: the K140 GNSS core of the Exynos 7870 with open firmware and an open
# library. HALs may not use the network, so assisted GPS is a program of its own.
PRODUCT_PACKAGES += \
    android.hardware.gnss-service.gtaxlwifi \
    gps.default.kepler \
    kgnss-supl
PRODUCT_COPY_FILES += \
    $(LTE_PATH)/configs/gps_debug.conf:$(TARGET_COPY_OUT_VENDOR)/etc/gps_debug.conf \
    $(LTE_PATH)/firmware/open-gnss-k140.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/open-gnss-k140.bin
PRODUCT_VENDOR_PROPERTIES += \
    ro.vendor.gps.supl_service=1

# Less transmit power while the tablet is held at an antenna (grip/README.md)
PRODUCT_PACKAGES += \
    gtaxllte-gripd

# LTE: shannond, with the modem's own firmware. The setup copies that and the
# modem's settings out of RADIO and EFS at the first start, reading only.
PRODUCT_PACKAGES += \
    android.hardware.radio-service.gtaxllte
PRODUCT_COPY_FILES += \
    $(LTE_PATH)/configs/permissions/gtaxllte-telephony.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/gtaxllte-telephony.xml \
    $(LTE_PATH)/rootdir/bin/gtaxllte-modem-setup.sh:$(TARGET_COPY_OUT_VENDOR)/bin/gtaxllte-modem-setup.sh \
    $(LTE_PATH)/rootdir/etc/init/gtaxllte-modem.rc:$(TARGET_COPY_OUT_VENDOR)/etc/init/gtaxllte-modem.rc
PRODUCT_PACKAGES += \
    gtaxllte_modem_link \
    gtaxllte_modem_nv_link
# LTE, 3G and 2G
PRODUCT_VENDOR_PROPERTIES += \
    ro.telephony.default_network=9

# Video: open firmware for the MFC
PRODUCT_COPY_FILES += \
    $(LTE_PATH)/firmware/s5p-mfc-v10.fw:$(TARGET_COPY_OUT_VENDOR)/firmware/s5p-mfc-v10.fw

# Wi-Fi and Bluetooth firmware: tools/radio-firmware.sh makes it before the build
PRODUCT_COPY_FILES += \
    $(LTE_PATH)/firmware/radio/ath10k/QCA9377/hw1.0/board.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/ath10k/QCA9377/hw1.0/board.bin \
    $(LTE_PATH)/firmware/radio/ath10k/QCA9377/hw1.0/firmware-sdio-5.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/ath10k/QCA9377/hw1.0/firmware-sdio-5.bin \
    $(LTE_PATH)/firmware/radio/qca/rampatch_00230302.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/qca/rampatch_00230302.bin \
    $(LTE_PATH)/firmware/radio/qca/nvm_00230302.bin:$(TARGET_COPY_OUT_VENDOR)/firmware/qca/nvm_00230302.bin \
    $(LTE_PATH)/firmware/radio/qca/NOTICE.qca:$(TARGET_COPY_OUT_VENDOR)/firmware/qca/NOTICE.qca \
    $(LTE_PATH)/firmware/radio/qca/LICENSE.QualcommAtheros-ath10k:$(TARGET_COPY_OUT_VENDOR)/firmware/qca/LICENSE.QualcommAtheros-ath10k \
    $(LTE_PATH)/firmware/radio/LICENSE.open-qca9377-firmware:$(TARGET_COPY_OUT_VENDOR)/firmware/LICENSE.open-qca9377-firmware

# Recovery takes install packages of our user builds: their public certificate
# (tools/release.sh signs them with its key)
PRODUCT_EXTRA_RECOVERY_KEYS += $(LTE_PATH)/certs/releasekey

# Overlays
PRODUCT_PACKAGES += \
    T585TelephonyOverlay \
    T585SettingsOverlay \
    T585TimeOverlay
