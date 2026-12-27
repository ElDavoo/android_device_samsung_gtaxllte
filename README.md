# LineageOS 24 (Android 17) for the Samsung Galaxy Tab A 10.1 2016 LTE (SM-T585, gtaxllte)

Device tree with **open firmware, libraries and services** for LTE, GPS and video, on a mainline Linux kernel. It builds on the tree of the Wi-Fi model, [android_device_samsung_gtaxlwifi](https://github.com/alessandro-fontana/android_device_samsung_gtaxlwifi) (SM-T580) by Alessandro Fontana.

| Part | What runs | Source |
|---|---|---|
| Kernel | mainline Linux 7.3 with the modem, the GNSS core and the T585's device tree | [linux-exynos7870, gtaxllte/7.3](https://github.com/ElDavoo/linux-exynos7870/tree/gtaxllte/7.3) |
| LTE | shannond instead of Samsung's RIL | [hardware_samsung_shannond](https://github.com/ElDavoo/hardware_samsung_shannond/tree/gtaxllte), originally for the Galaxy A3 2017 |
| GPS, GLONASS, BeiDou, Galileo with OSNMA | open library and open firmware | [open-exynos-gnss](https://github.com/ElDavoo/open-exynos-gnss), [open-exynos-gnss-firmware](https://github.com/ElDavoo/open-exynos-gnss-firmware) |
| Video decoder and encoder | open firmware | [open-exynos-mfc](https://github.com/ElDavoo/open-exynos-mfc) |
| Wi-Fi | open firmware, needs the calibration file of the tablet | [open-qca9377-firmware](https://github.com/ElDavoo/open-qca9377-firmware) |

`firmware/` has the open firmware as built from these repositories (MIT licence).

## What is not in here

- The **modem's own firmware** is signed by Samsung and stays closed. `rootdir/bin/gtaxllte-modem-setup.sh` copies it from the tablet's own RADIO partition at the first start, and the modem's settings from EFS. Both partitions are only read.
- **Wi-Fi calibration (`board.bin`) and Bluetooth** files belong to Samsung and Qualcomm. The build leaves them out; without them there is no Wi-Fi and no Bluetooth. `vendor/samsung/gtaxllte/gtaxllte-vendor.mk` is included if it exists.
- Widevine.

## Building

```sh
repo init -u https://github.com/LineageOS/android.git -b lineage-24.0 --git-lfs
# local_manifests/gtaxllte.xml from https://github.com/ElDavoo/gtaxlwifi-lineageos (branch ci) into .repo/local_manifests/
repo sync
# apply patches/ from there, then
source build/envsetup.sh && breakfast gtaxllte && mka bacon
```

**State: 27 December 2026, new.** The parts have been running on one SM-T585 as a Magisk module; this tree was made from it.
