# Passive 470f radio decoder

Use a HackRF One for offline IQ analysis or collect the short packet history from the ESP8266 and CC1101 receiver. Keep captures local. They can contain RF identifiers and private installation settings.

For a new IQ recording, tune the receiver to 868.275 MHz and use signed 8-bit interleaved I/Q at 2 MS/s. This example records ten seconds with a HackRF One.

```sh
umask 077
hackrf_transfer -r /tmp/display.cs8 -f 868275000 -s 2000000 -n 20000000 -l 24 -g 24 -a 0 -p 0
cc -O3 hackrf-470f/decode_cc1101.c -lm -o /tmp/f47-decode
cc -O3 hackrf-470f/recover_replies.c -lm -o /tmp/f47-recover
/tmp/f47-decode /tmp/display.cs8 --weak > /tmp/requests.csv
/tmp/f47-recover /tmp/display.cs8 < /tmp/requests.csv > /tmp/replies.csv
node hackrf-470f/rf_to_json.js < /tmp/replies.csv | node integrations/normalize_rf_event.js > /tmp/states.ndjson
```

With a running ESP, `capture_esp.py HOST /private/path/capture.ndjson --seconds 120` collects packets over HTTP. Run `pair_replies.py` on that file to summarize exchanges. Both scripts use Python 3.

See the [protocol notes](PROTOCOL.md), [register comparison](../docs/370F_COMPARISON.md) and [live validation](../docs/LIVE_CC1101_VALIDATION.md).
