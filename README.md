# DALI Libary for Arduino

This Arduino library facilitates communication with a DALI bus, a standard protocol used for controlling lighting systems. DALI (Digital Addressable Lighting Interface) provides a straightforward way to digitally address and control luminaires.

To meet the stringent demands of precise timing, the critical part of the signal processing is offloaded to specialized hardware modules. On the RP2xxx platform, this is achieved using Programmable I/O (PIO), while the ESP platform utilizes the Remote Control (RMT) module. This architecture ensures reliable and accurate data transmission within the DALI system.

Moreover, the library supports the simultaneous operation of multiple buses. However, on the RP2xxx platform, only two buses can be used because only one PIO is available, and its four state machines are fully occupied.

## DataLinkLayer

Inialize a datalinklayer

```
Dali::DataLinkLayer dll;

void setup() {
    dll.init(TX_PIN, RX_PIN);
}

void loop() {
    dll.process();
}
```

To send a frame, a `Dali::Frame` must be created and populated. The raw data is stored in the `data` field, and the `size` field specifies its length in bits (up to 32 bits). Since the frame type cannot be determined directly, additional information can be stored in the `flags` field.

For example, if you are implementing the gateway yourself, the `DALI_FRAME_FORWARD` flag should be set; only then will the response callback be invoked.

Additionally, a reference can be provided that will be carried over to the received frame, including any potential backward frame.

```
Dali::Frame frame;
frame.data = 0xFFFFFFFF;
frame.size = 16; // dali spec allow upto 32 bits
frame.flags = DALI_FRAME_FORWARD; // Only DALI_FRAME_FORWARD will wait for response an call callback
frame.ref = 1234 // A reference that is adopted upon receiving the telegram. It is also carried over to any potential backward frame.
dll1.addTransmitFrame(txFrame);
```

To receive a `Dali::Frame`, multiple callbacks can be registered using `registerMonitor()`. All registered callbacks are invoked when a frame arrives, and each receives the corresponding `Dali::Frame`. The frame’s actual data is stored in the `data` and `size` fields.

Additionally, a timestamp (obtained via `micros()`) is recorded in the `Dali::Frame`. If the frame was sent by the same device, the reference to the sent frame is also carried over, which applies similarly to any potential backward frame.

The `flags` field provides further information about the frame. For example, `DALI_FRAME_ECHO` indicates that the frame was self-transmitted, while `DALI_FRAME_ERROR` is set when the received frame is faulty. Another flag, `DALI_FRAME_COLLISION`, signals that a transmitted frame was not immediately received, indicating a collision.

Keep in mind that frames cannot always be reliably flagged as faulty because there is no CRC or equivalent mechanism to definitively verify their integrity. In such cases, a frame may simply be shorter than expected. Therefore, it is advisable to verify the frame length at the application layer.

```
dll.registerMonitor(onDaliFrame);

void onDaliFrame(Dali::Frame frame)
{
    printf("  Monitor: 0x%08X (S: %u - F: %u)\n", frame.data, frame.size, frame.flags);
}
```

### Notice & Todos

At present, only the RMT and PIO implementations are available. In theory, a software-based transmitter and an interrupt-based receiver could also be developed. However, since the existing solutions meet the current requirements, these alternatives have not been implemented. Pull requests are, however, very welcome.

 

## Slave (control gear)

A `Dali::Slave` is one logical DALI control gear unit (IEC 62386-102) with its own short address, groups,
DTRs and memory banks. It does not own the data link layer: all slaves of one bus share the same
`DataLinkLayer` object, and `dll.process()` is called once per bus, `slave.process()` once per slave.
What the gear actually switches or dims is defined by a device type (`DeviceTypes::Dt6Led`, `DeviceTypes::Dt7Switching`, ...)
that drives an output (`Outputs::Gpio`, `Outputs::Pwm`, ...).

All objects are created statically and must outlive the slave. Device types, memory banks, bus unit and
storage are attached **before** `slave.init()`; `dll.init()` comes first.

### One slave

```
#include "Dali/DataLinkLayer/Hardware.h"
#include "Dali/Slave.h"
#include "Dali/DeviceTypes/Dt6Led.h"
#include "Dali/MemoryBanks/Bank1.h"
#include "Dali/Outputs/Pwm.h"
#include "Dali/Storage/Nvs.h"           // Arduino/RP2040: Dali/Storage/LittleFs.h

static Dali::DataLinkLayer::Hardware dll;              // one per bus

static Dali::Outputs::Pwm ledOutput(LED_PIN, LEDC_CHANNEL_0, LEDC_TIMER_0);
static Dali::DeviceTypes::Dt6Led ledDt(ledOutput);     // DT6: dimmable LED
static Dali::MemoryBanks::Bank1 ledBank1;              // optional: OEM data
static Dali::BusUnitInfo unit;                         // GTIN, serial number, versions (memory bank 0)
static Dali::Storage::Nvs storage;                     // optional: keeps address, groups, levels, memory bank 1 over a power cycle
static Dali::Slave led(dll, unit, 0);                  // index 0 of 1 logical unit

void setup()
{
    // nvs_flash_init();                // ESP-IDF, before the storage is used (Arduino/RP2040: LittleFS.begin())
    unit.setGtin(0);                    // fill in the device data (see below)
    unit.setId(serialNumber);
    unit.firmwareMajor = 1;
    unit.controlGearUnits = 1;

    dll.init(TX_PIN, RX_PIN);

    led.storage(storage);
    led.addMemoryBank(ledBank1);
    led.addDeviceType(ledDt);
    led.init();                         // power on: load NVM variables and memory banks, power on level
}

void loop()                             // ESP-IDF: a task with a 1 ms period
{
    dll.process();                      // once per bus
    led.process();                      // fading of the outputs, deferred saving, initialisation timeout
}
```

The minimum is `BusUnitInfo unit; Slave slave(dll, unit, 0); slave.addDeviceType(dt); slave.init();`. An empty
`BusUnitInfo` shows zeros (GTIN, serial number, versions) and one logical unit in memory bank 0. The index is also
the prefix of the log messages (`Slave<0>: ...`). Without `storage()` short address, groups, levels and memory bank 1
are lost at power off, and a new random address is generated at every power on.

After the first `init()` the slave has no short address. It gets one from the master via the random address search
(INITIALISE, RANDOMISE, COMPARE, ...) or with DTR0 + SET SHORT ADDRESS (`DTR_AS_SHORT`) to `unaddressed()` gear.

### Two (or more) slaves on one chip

Several slaves on one chip and one bus form **one bus unit with several logical control gear units**
(IEC 62386-102 9.10.7). Each slave has its own short address, groups, DTRs, write enable and memory bank 1;
they share the data link layer, the `BusUnitInfo` and the storage:

```
static Dali::DataLinkLayer::Hardware dll;              // shared bus
static Dali::BusUnitInfo unit;                         // shared: equal memory bank 0 locations 0x03-0x19
static Dali::Storage::Nvs storage;                     // shared: keys "g<index>nvm", "g<index>mb<bank>", e.g. g0nvm, g0mb1

// gear 0: relay (DT7)
static Dali::Outputs::Gpio relayOutput(RELAY_PIN);
static Dali::DeviceTypes::Dt7Switching relayDt(relayOutput);
static Dali::MemoryBanks::Bank1 relayBank1;
static Dali::Slave relay(dll, unit, 0);                // index 0 (memory bank 0, location 0x1A)

// gear 1: dimmable LED (DT6)
static Dali::Outputs::Pwm ledOutput(LED_PIN, LEDC_CHANNEL_0, LEDC_TIMER_0);
static Dali::DeviceTypes::Dt6Led ledDt(ledOutput);
static Dali::MemoryBanks::Bank1 ledBank1;
static Dali::Slave led(dll, unit, 1);                  // index 1

void setup()
{
    unit.controlGearUnits = 2;          // number of slaves (memory bank 0, location 0x19)
    dll.init(TX_PIN, RX_PIN);

    relay.storage(storage);
    relay.addMemoryBank(relayBank1);
    relay.addDeviceType(relayDt);
    relay.init();

    led.storage(storage);
    led.addMemoryBank(ledBank1);
    led.addDeviceType(ledDt);
    led.init();
}

void loop()
{
    dll.process();                      // once for the bus, not per slave
    relay.process();
    led.process();
}
```

Rules:
- every slave needs its **own** device type, output and memory bank objects; only `dll`, `unit` and `storage` are shared,
- the index passed to the constructor must be unique (0 to `controlGearUnits - 1`), it also separates the storage keys,
- one slave can carry several device types (`addDeviceType()` up to `DALI_MAX_DEVICE_TYPES`), several slaves are
  needed when the outputs shall be addressed separately.

When several slaves of one chip answer the same broadcast or group query, the data link layer merges their
answers into one backward frame (IEC 62386-101 9.6.2): identical answers are sent once, different answers as a
corrupted frame (active for 1.6 ms), which the master sees as a collision. A slave answering NO does not count.

## Slave: memory banks and storage

Memory banks follow IEC 62386-102 9.10. Bank 0 is built into every `Dali::Slave`, further banks
(e.g. `Dali::MemoryBanks::Bank1` for OEM data) are attached before `init()`. Own banks derive from
`Dali::MemoryBanks::Base`, which already handles location 0x00, the lock byte 0x02 and 0xFF.

```
static Dali::BusUnitInfo unit;          // GTIN, serial number, versions; shared by all slaves of the device
static Dali::Storage::Nvs storage;      // ESP32 (nvs_flash_init() first); Arduino/RP2040: Dali::Storage::LittleFs (LittleFS.begin() first)
static Dali::MemoryBanks::Bank1 bank1;
static Dali::Slave slave(dll, unit, 0); // index of the slave in the device (memory bank 0, location 0x1A)

slave.storage(storage);
slave.addMemoryBank(bank1);
slave.init();

// luminaire information (bank 1, 0x03-0x20), only needed once: unchanged values are not saved again
bank1.setLuminaireGtin(0x0123456789AB);
bank1.setLuminaireId(0x0000000000000001);
bank1.setDateOfManufacture(26, 50);     // YY, WW
bank1.setNominalInputPower(40);         // W
bank1.setPowerAtMinimumDimLevel(2);     // W
bank1.setNominalMainsVoltage(220, 240); // V
bank1.setNominalLightOutput(4000);      // lm
bank1.setCri(90);
```

Scenes 0-15 (SET SCENE, REMOVE FROM SCENE, GO TO SCENE, QUERY SCENE LEVEL) are built into every slave. The levels
are stored under the key `g<index>scn`, a slave that is not part of a scene has the level 255 (MASK). There is no
fading yet, GO TO SCENE changes the level immediately. Device types can add their own values to a scene with the
`scene...()` functions of `Dali::DeviceTypes::Base`, and store non-volatile values under the key `g<index>dt<type>`
with `persistentData()` and `markDirty()`.

Changed non-volatile content is saved by `slave.process()` after `DALI_NVM_SAVE_DELAY_US` (2 s) without further
changes and while the bus is idle. `slave.flush()` saves immediately. Every record carries a layout version and a
CRC32; missing or damaged records give the factory values.

The master helpers `selectMemoryLocation()`, `sendReadMemoryLocation()`, `sendEnableWriteMemory()` and
`sendWriteMemoryLocation()` build the read and write sequences.

## GTIN of OpenDali devices

OpenDali devices are recognized by the GTIN in memory bank 0 (locations 0x03-0x08). It is a GTIN-13 with this structure:

| Digits | Value | Meaning |
|---|---|---|
| 1 | `2` | GS1 prefix range 200-299, reserved for restricted circulation |
| 2-9 | `68657673` | "DALI" as decimal ASCII codes |
| 10-12 | `000`-`999` | product number, see the list below |
| 13 | `0`-`9` | GTIN-13 check digit |

```
unit.setGtin(2686576730015);                        // slave: product 001

bool isOpenDali = gtin / 10000 == 268657673;        // master: gtin read from memory bank 0
uint16_t product = gtin / 10 % 1000;
```

**Note:** These numbers are not assigned by GS1 and not guaranteed to be unique worldwide, others may use the same
range internally. They are meant for prototypes and DIY devices only. Devices that are sold or DALI-2 certified need
their own GTIN from GS1. Single devices are told apart by the identification number (locations 0x0B-0x12).

### Check digit

Multiply the first 12 digits from left to right alternately by 1 and 3 and add up the results. The check digit is the
difference to the next multiple of 10 (0 if the sum already is a multiple of 10).

Example for product 001 (`268657673001`):

| Digit | 2 | 6 | 8 | 6 | 5 | 7 | 6 | 7 | 3 | 0 | 0 | 1 |
|---|---|---|---|---|---|---|---|---|---|---|---|---|
| Factor | 1 | 3 | 1 | 3 | 1 | 3 | 1 | 3 | 1 | 3 | 1 | 3 |
| Result | 2 | 18 | 8 | 18 | 5 | 21 | 6 | 21 | 3 | 0 | 0 | 3 |

The sum is 105, the next multiple of 10 is 110, so the check digit is 110 - 105 = **5** and the GTIN is `2686576730015`.

The library does not verify the check digit, but it is part of every GTIN and must not be left out.

### Available products

| Product number | GTIN | Device |
|---|---|---|
| 001 | `2686576730015` | 4 channel RGBW device |

New products get the next free product number and are added to this list.

## Energy reporting (device type 51, IEC 62386-252)

`Dali::DeviceTypes::Dt51Energy` adds memory bank 202 (active energy and power) to the slave. Bank 202 is common
for all logical units, so one object is attached to all slaves of the device. The application only reports the
measured input power; the energy is integrated by the library:

```
static Dali::DeviceTypes::Dt51Energy energy(-3, -1);  // energy in mWh, power in 0.1 W

relay.addDeviceType(energy);           // the same object for all slaves
led.addDeviceType(energy);

energy.setActivePower(milliwatt);      // from any task, at every change (e.g. while dimming)
```

- `setActivePower()` adds the energy of the previous power up to now and stores the new value, so every change counts.
- `slave.process()` continues the integration for constant power and updates bank 202 (refresh well below 30 s).
- Until the first value (or after `powerUnavailable()`) the power reads TMASK.
- Multi-byte values (energy 48 bit, power 32 bit) are latched when their MSB is read; lock byte 0xAA latches the whole bank.
- The energy is saved at most every `DALI_ENERGY_SAVE_INTERVAL_US` (30 s) when its shown value changed, under the key
  `mb202` (without slave index).
