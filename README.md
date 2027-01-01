# LineageOS 24 (Android 17) for the Samsung Galaxy Tab A 10.1 2016 LTE (SM-T585, gtaxllte)

Device tree with **open firmware, libraries and services** for LTE, GPS and video, on a mainline Linux kernel. It builds on the tree of the Wi-Fi model, [android_device_samsung_gtaxlwifi](https://github.com/alessandro-fontana/android_device_samsung_gtaxlwifi) (SM-T580) by Alessandro Fontana.

| Part | What runs | Source |
|---|---|---|
| Kernel | mainline Linux 7.3 with the modem, the GNSS core and the T585's device tree | [linux-exynos7870, gtaxllte/7.3](https://github.com/ElDavoo/linux-exynos7870/tree/gtaxllte/7.3) |
| LTE | shannond instead of Samsung's RIL | [hardware_samsung_shannond](https://github.com/ElDavoo/hardware_samsung_shannond/tree/gtaxllte), originally for the Galaxy A3 2017 |
| GPS, GLONASS, BeiDou, Galileo with OSNMA | open library and open firmware | [open-exynos-gnss](https://github.com/ElDavoo/open-exynos-gnss), [open-exynos-gnss-firmware](https://github.com/ElDavoo/open-exynos-gnss-firmware) |
| Video decoder and encoder | open firmware | [open-exynos-mfc](https://github.com/ElDavoo/open-exynos-mfc) |
| Wi-Fi | open firmware, with radio tables and the calibration file taken from Samsung's closed files | [open-qca9377-firmware](https://github.com/ElDavoo/open-qca9377-firmware) |
| Grip (SAR) sensors | less mobile and Wi-Fi transmit power while the tablet is held at an antenna | [grip/](grip/README.md) |
| Vibration motor (the Wi-Fi model has none) | a driver built next to the kernel, and LineageOS' vibrator service | [kmod/vibrator/](kmod/vibrator/) |

`firmware/` has the open firmware as built from these repositories (MIT licence).

## Files of others

This repository has none. `tools/radio-firmware.sh` fetches them before the build, at fixed revisions and checked: Samsung's Wi-Fi calibration file (`board.bin`) and the closed Wi-Fi firmware from which our build takes radio tables ([android_vendor_samsung_gtaxllte](https://github.com/Valera1978/android_vendor_samsung_gtaxllte)), and Qualcomm's Bluetooth files from [linux-firmware](https://gitlab.com/kernel-firmware/linux-firmware). Widevine is not included.

## Building

```sh
repo init -u https://github.com/LineageOS/android.git -b lineage-24.0 --git-lfs
# local_manifests/gtaxllte.xml from https://github.com/ElDavoo/gtaxlwifi-lineageos (branch ci) into .repo/local_manifests/
repo sync
# apply patches/ from there, then
device/samsung/gtaxllte/tools/radio-firmware.sh   # needs nix
source build/envsetup.sh && breakfast gtaxllte && mka bacon
```

**State: 27 December 2026, new.** The parts have been running on one SM-T585 as a Magisk module; this tree was made from it.

## USB with the screen off

In suspend the USB controller is off and the computer loses the tablet every few seconds. The health service in [android_device_samsung_gtaxlwifi](https://github.com/ElDavoo/android_device_samsung_gtaxlwifi/tree/t585) (`hal/health/`) holds a wake lock while a computer is connected; this tree takes it from there.

## Call sound: how the hardware works

State: 27 December 2026. **In the ROM, but never heard in a real call.** Tested on the tablet without a call: Android's "in call" state switches the path, the microphone, the volume steps and mute; apps can still play and record meanwhile; everything is undone at the end, also when the audio service crashes in between. The modem's clock line is only in the device tree of the new kernel and was tested by hand.

The modem's sound does not go through Android. It arrives inside the Exynos at input 2 of the digital mixer (s1402x, `0x14880000`), which adds it to Android's own sound on the way to the codec (RT5659), and sends the codec's microphone back to the modem:

```
Android (I2S0) -> input 1 --+
modem          -> input 2 --+--> mixer --> codec --> speaker, headphones
modem          <-- microphone <----------- codec
```

| Register | Without a call | In a call | Meaning |
|---|---|---|---|
| `0x148d083c` (clock controller) | 0 | 1 | lets the modem's bit clock through. Without it there is silence |
| `0x14` input 2 | `0x62` after a reset | `0x00` | I2S, 16 bit, 32 bit clocks per sample; the modem gives the clock, at the call's sample rate |
| `0x3c` parts that run | `0x08` | `0x0a` | bit 1: converter from the modem's sample rate to 48 kHz |
| `0x40` mixer | `0x08` | `0x88` | bit 7: input 2 on. Bits 4 to 6: attenuation, 0 is none, 7 is 20.56 dB |
| `0x34` mixer for recordings | `0x00` | `0x88` | both inputs, so that an app could record the call |
| `0x58` what goes out | `0x01` | `0x0a` | bits 3 to 5 = 1: the modem gets the codec's microphone. Bits 0 to 2 = 2: Android records the mixer for recordings |
| `0x00` | `0x03` | `0x01`, then `0x03` | starts the data path again after every change |

- The modem's sound is only on the left channel, so the codec takes the left one for both sides during a call
- The codec runs only while Android plays or records something. So the audio HAL plays silence during a call when no app plays
- Speaker or headset, volume (0 to 5) and mute are told to the modem by shannond (`vendor.audio.call_path`, `call_volume`, `call_mute`); the modem sets the level and removes the echo
- For a Bluetooth headset, input 3 is used in the same way (`SRC3`, bit 2 of `0x3c`)

Who does what:

| Part | Task |
|---|---|
| [Mixer driver](https://github.com/ElDavoo/linux-exynos7870/blob/gtaxllte/7.3/sound/soc/samsung/s1402x.c) | the control `Modem Call Switch`: clock, input 2, way back to the modem. Keeps the tablet awake meanwhile. The registers for recording a call (`0x34`, bits 0 to 2 of `0x58`) are left alone |
| [Patch for TinyHAL](https://github.com/ElDavoo/gtaxlwifi-lineageos/tree/ci/patches/external_tinyhal) | follows Android's "in call" state, output device, volume and mute |
| `configs/audio/audio.gtaxllte.xml` | the stream `call`: which controls belong to a call |
| [shannond](https://github.com/ElDavoo/hardware_samsung_shannond) | tells the modem |

The switches are those of Samsung's `mixer_paths.xml` (`route-cp`). The clock gate and the left channel are known from the [Galaxy A3 2017 project](https://github.com/a3y17lte-mainline), whose [mixer driver](https://github.com/a3y17lte-mainline/kernel_samsung_exynos7870/blob/HEAD/sound/soc/samsung/exynos7870-audmixer.c) and [audio HAL](https://github.com/a3y17lte-mainline/device_samsung_a3y17lte/tree/HEAD/aidl/audio) have calls with sound.

`tools/callpath.c` switches this path by hand, as root, and shows how loud the call is.
