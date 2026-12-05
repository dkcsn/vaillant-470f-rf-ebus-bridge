# CC1101 per-module frequency calibration

## Why this is a local setting

An inexpensive CC1101 module can have a crystal-frequency offset. The RF
profile must be centred accurately enough that a peer receiver can demodulate
the narrow-band 2-GFSK signal. A correction measured on one physical module is
not a valid default for another, so CalorBridge stores the correction in that
device's EEPROM rather than in the repository.

The active firmware exposes **RF frequency calibration** under Setup. It writes
the signed `FSCTRL0.FREQOFF` register, accepts an offset between -120 and +120
steps, defaults to zero, and reboots after saving. With the 26 MHz crystal, one
step is 1.586914 kHz. `FREQOFF` is added to the base frequency before the
shared synthesizer is used, so the same correction applies to both RX and TX.
The base channel word itself remains unchanged.

`/diagnostics.json` exposes:

- `rf_frequency_offset_steps`
- `rf_frequency_offset_khz`
- `rf_frequency_offset_register`
- `rf_base_frequency_register_low`

No installation identity, credentials, or measured site-specific value belongs
in source control.

## Reproducible measurement

1. Build the bounded active profile `esp8266_d1_mini_active_read5`.
2. Use a measurement receiver such as HackRF close to the module. Capture 2 MS/s
   signed IQ around the target channel while starting the password-gated fixed
   read test.
3. Inspect the capture with `hackrf-470f/inspect_tx_spectrum.c`. Expected test
   bursts are separated by approximately 550 ms.
4. Record the measured carrier error for a small number of `FREQOFF` settings
   in a CSV file and render `hackrf-470f/render_calibration_sweep.js`. The SVG
   makes an erroneous sign or a non-linear result obvious.
5. Select the setting whose measured error is closest to zero, save it in
   Setup, and repeat one normal 0 dBm measurement. Restore the normal profile
   after any short-range, high-power bench measurement.

The received-packet `FREQEST` value is useful as a health signal, but is not a
complete absolute calibration source: it contains the frequency error of both
the CC1101 and the remote 470f transmitter. Use it to check that valid packets
cluster near zero after the local correction; use the HackRF measurement to set
the module's absolute transmit frequency.

The renderer has no package dependencies:

```sh
node hackrf-470f/render_calibration_sweep.js \
  hackrf-470f/calibration-sweep.example.csv \
  /tmp/calibration-sweep.svg
```

The CSV's `carrier_error_khz` is always `measured carrier − intended carrier`.
Do not retain the illustrative points in the example file as if they were a
measurement from a different physical module.

![Example calibration sweep](images/frequency-calibration-sweep.svg)

## Validation outcome for the development module

The development module was measured approximately 30 kHz low before
calibration. With its separately stored correction applied, a normal 0 dBm
17-frame fixed test produced 17 observed HackRF bursts at the expected
approximately 550 ms cadence. The signal energy was centred at the capture
channel with the expected GFSK deviation lobes. This validates the CC1101 TX
state sequence and RF centring; it does **not** prove that a 470f receiver will
reply over RF to every read request.
