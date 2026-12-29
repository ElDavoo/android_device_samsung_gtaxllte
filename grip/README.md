# Grip sensors: less transmit power while the tablet is held at an antenna

Radio equipment is certified for how much of its energy a body close to it
takes up (SAR). The SM-T585 passes with less than its full power near an
antenna: two capacitive sensors tell when something is there, and the
transmitters then turn down. Without this, the tablet transmits at full power
whatever touches it.

**State (2026-12-29):** tried on an SM-T585 with the service started by hand
(the device tree of this kernel added to another build). Both sensors notice a
hand, their interrupts arrive, and the Wi-Fi limit goes from 26 to 11 dBm on
5 GHz and back, with the network staying up. The modem lowers its power when
the new radio service passes the flag on (below). Not tried: 2.4 GHz, waking
from sleep, and the whole of it in a finished ROM.

## The hardware

| | mobile antenna | Wi-Fi and Bluetooth antenna |
|---|---|---|
| where | top left | top right |
| chip | Semtech SX9306 | Semtech SX9306 |
| bus | I2C at `0x13860000` (mainline `i2c3`) | I2C at `0x13890000` (mainline `i2c6`) |
| address | `0x28` | `0x2b` |
| interrupt | `gpa2-4`, low until read, no pull | `gpa2-3`, the same |

The electrode is on input CS2 of each chip. Registers, as the vendor sets them
up:

| register | value | |
|---|---|---|
| `0x06` | `0x24` | scan period, CS2 alone enabled |
| `0x07` | `0x43` | small range |
| `0x08` | `0x57` | gain, frequency, resolution |
| `0x09` | `0x02` | raw data filter |
| `0x0a` | `0x80` | average threshold |
| `0x0b` | `0x17` | average filters |
| `0x0c` | `0x08` | proximity threshold |
| `0x0d`, `0x0e` | `0x00` | hysteresis, unused |
| `0x0f`, `0x10` | `0xc0`, `0xaa` | SAR engine, not used here |
| `0x03` | `0x60` | interrupt on becoming near and far |

`0x7f` = `0xde` resets the chip. `0x00` = `0xff` compensates: what is there now
becomes "nothing near". `0x01` bit 6 says that CS2 is near. The vendor
compensates again when a charger is plugged or pulled and when the cover is
closed, as both move the baseline.

The vendor's values are in the device tree of the stock boot image and in the
kernel source Samsung publishes (`drivers/sensors/sx9306*`). `0x06` to `0x0c`
are set the same by the kernel's driver from the device tree; the chips held
exactly these values when read back.

## What the service does

The kernel's `sx9500` driver runs the chips (the SX9306 has the same
registers); the device tree gives it the vendor's analog settings.
`gtaxllte-gripd` writes the threshold of 160 and the scan period, takes the
drivers' threshold events and looks every two seconds anyway.

- **Mobile:** it sets `vendor.radio.grip` to `1` or `0`. The radio service
  passes that to the modem, which holds its own reduction for every band.
- **Wi-Fi:** while near, it limits the radio to 14 dBm on 2.4 GHz and 11 dBm on
  5 GHz (the vendor's `grippower.info` for this tablet reads `14:11`), over
  nl80211, the same limit `iw dev wlan0 set txpower limit` sets.
- **Bluetooth** transmits at 11.5 dBm at most and needs no reduction.

A sensor that is not there or cannot be set up counts as near. When the service
starts, what is there becomes "nothing near": the driver has no way to say
whether a sensor that is on already is near.

`adb shell /vendor/bin/gtaxllte-gripd dump` (as root) prints the measurements,
for trying it out with a hand. It changes nothing.

## Seen on the tablet

These were measured with an earlier service that read the registers itself.
With the kernel's `sx9500` driver both sensors noticed a palm on the top edge as well, and the Wi-Fi limit followed (29 December).

The difference register (`0x25`, `0x26`) is what the threshold of 160 is
compared with:

| | mobile | Wi-Fi and Bluetooth |
|---|---|---|
| nothing near | 0 to 5 | up to about 80 |
| hand | up to about 450 | up to about 970 |

For the top right sensor, fingers around the corner stayed below the threshold
(126); a palm on the top edge there is detected.

The modem, with the flag set by hand during a long upload over LTE (band 1,
RSRP -94 dBm, 24 readings, twelve each way, taking turns):

| flag | transmit power the modem reports |
|---|---|
| near | 9 to 14 dBm, never above 14 |
| far | 8 to 21 dBm, depending on how much it sends |

It reports the power on a service screen, the one behind `*#0011#`:
`IPC_SVC_ENTER` (`0x0B01`, type set) with mode 4, type 0, third byte 0; the
lines arrive as `IPC_SVC_DISPLAY_SCREEN` (`0x0B05`): a count, then per line a
16 bit number and 32 characters. The line `Tx Pwr` shows `--` while the radio is
idle. The message with the flag gets no answer.

## The modem's message

Samsung's IPC format, channel FMT:

| field | value |
|---|---|
| main command | `0x0A` (MISC) |
| sub command | `0x10` |
| type | `0x05` (event: no answer) |
| payload | 32 bits, little endian: a set of reasons to reduce power. Bit 0: the grip sensor is near |

The vendor's Android sends the whole set each time it changes; `0` takes the
reduction away. Its other bits are for a flip cover's lid (`0x1000`) and a
certified cover (`0x4000`), which this tablet does not use.

## For comparison: the power levels

From the report of the US certification (FCC ID `A3LSMT585`), with a sensor
active the mobile power goes down by 3.5 to 9.5 dB depending on the band, and
Wi-Fi on 5 GHz stays at about 11 dBm.
