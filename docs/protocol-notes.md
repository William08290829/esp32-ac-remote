# Protocol notes

Every constant and behaviour below was checked against the IRremoteESP8266 source (`src/ir_Coolix.*`, `src/ir_Panasonic.*`).

## HERAN — COOLIX 24-bit

Remote RG10T(F)/BGEF, captured with IRremote `ReceiveDump` and decoded by hand.

### Frame

```
header -> [byte0, ~byte0, byte1, ~byte1, byte2, ~byte2] -> footer   x2 (the whole frame is sent twice)
```

Each data byte is followed by its bitwise inverse; there is no checksum. MSB first. 38 kHz carrier.

| Item | µs |
|---|---|
| tick | 276 |
| header mark / space | 4692 / 4416 |
| bit mark | 552 |
| one space / zero space | 1656 / 552 |
| section gap | 5244 |

### 24-bit field layout (bit 0 = LSB)

| Bits | Field |
|---|---|
| 23–20 | fixed `0b1011` |
| 18–16 | observed constant `0b010` |
| 15–13 | fan: `100` min, `010` med, `001` max, `101` auto |
| 12–8 | SensorTemp, `0b11111` = ignore |
| 7–4 | temperature (Gray code, see below) |
| 3–2 | mode: `00` cool, `01` dry, `10` auto, `11` heat |

Temperature: 17→`0000` 18→`0001` 19→`0011` 20→`0010` 21→`0110` 22→`0111` 23→`0101`
24→`0100` 25→`1100` 26→`1101` 27→`1001` 28→`1000` 29→`1010` 30→`1011`

Power off is the fixed code `0xB27BE0` (`kCoolixOff`).

### Verification

| Source | Value |
|---|---|
| Captured remote: on, 25 °C, cool, min fan | `0xB29FC0` |
| Captured remote: 26 °C | `0xB29FD0` |
| Captured remote: off | `0xB27BE0` |
| Library `kCoolixDefaultState` (25 °C, auto) | `0xB21FC8` |

The encoder reproduces all four values bit for bit.

### Timing skew in captures

The VS1838B receiver's AGC lengthens short marks, shortens long marks and compresses spaces
(e.g. 552 → ~600, 4692 → ~4450). **Always transmit with the library's nominal values, never the measured ones.**

## Panasonic — PANASONIC_AC (DKE)

### Frame

Two sections: 8 bytes + ~10 ms gap + 19 bytes, 27 bytes total. LSB first. 36.7 kHz carrier, 50 % duty cycle.

| Item | µs |
|---|---|
| header mark / space | 3456 / 1728 |
| bit mark | 432 |
| one space / zero space | 1296 / 432 |
| section gap | 10000 |

Checksum: `state[26] = (0xF4 + sum(state[0..25])) & 0xFF`.

### Captured remote state (on / cool / 24 °C / medium fan / auto swing)

```
02 20 E0 04 00 00 00 06 02 20 E0 04 00 31 30 80 5F 0D 00 0E E0 00 00 01 00 00 42
```

`IRPanasonicAc::getModel()` classifies it as **DKE** because `state[17]=0x0D` and `state[23]=0x01`.

### Why a template instead of `setModel()`

`setModel(kPanasonicDke)` writes `state[25]=0x06` (that byte is actually part of the clock field) and produces
swing settings that differ from the remote (Swing V = UNKNOWN, Swing H = Middle).
The firmware therefore loads the captured template with `setRaw()` and only uses setters for power, temperature
and fan; `getRaw()` recomputes the checksum. Rebuilding the remote's own settings reproduces the capture byte for byte.

### Fan

`setFan()` stores `speed + 3` (`kPanasonicAcFanDelta`). The captured `0x5F` has high nibble `5` = medium (2 + 3).
`kPanasonicAcFanMin` (stored as 3) never appears in the captures and may be rejected by this model.
