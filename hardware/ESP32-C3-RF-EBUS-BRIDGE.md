# ESP32-C3 dual receiver design

**Design proposal.** The current PlatformIO target is the ESP8266 D1 mini. This document describes a future C3 carrier. The pin assignments below require validation on the specific development board.

The carrier would combine two independent inputs. The thermostat's 868 MHz link feeds a CC1101 module over SPI with a GDO0 interrupt. A separate eBUS-TTL adapter feeds a level-shifted UART RX input. USB supplies logic power. Both inputs would feed the same field contract over Wi-Fi.

| Connection | Proposed C3 pin | Design note |
|---|---:|---|
| CC1101 SCK / MISO / MOSI | GPIO4 / 5 / 6 | Check the selected board's header and SPI assignment. |
| CC1101 CSN / GDO0 | GPIO7 / 10 | Separate chip select and packet-ready interrupt. |
| CC1101 GDO2 | GPIO3 | Optional diagnostic input. |
| eBUS UART RX | GPIO20 | Input from the 3.3 V buffer. Check conflicts with the board console. |
| eBUS UART TX | GPIO21 | Physically open, with the series component unpopulated. |
| LED / setup button | GPIO8 / 9 | Board-dependent strapping pins. Check boot levels before routing. |

Use an 868 MHz CC1101 module with a known crystal, an 868 MHz antenna and a short 50-ohm feed. Place 100 nF and 10 µF decoupling near the 3.3 V radio supply. A module keeps RF matching on the radio board. The verified ESP8266 tuning values and interrupt behavior are in the [firmware guide](../firmware/README.md).

Validate each input independently. First compare CRC-valid CC1101 packets with a passive HackRF capture. Then test the UART path with known simulator bytes, independent power, and TX physically disconnected. Confirm level shifting, polarity and bus isolation before combining the streams. See the [eBUS schematic and production notes](../ebus/README.md).

The web interface and MQTT/HTTP field keys can be reused on the C3. Additional work includes a C3 pin profile, flash layout and Wi-Fi onboarding, concurrent RF and UART receive tests, source-specific timestamps and a mapping policy for fields observed on both transports. A later Modbus TCP interface would need stable register addresses, scaling and validity indicators. The wired bridge and complete weekday-to-schedule mapping remain experimental.
