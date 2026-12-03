# RF identity analysis

## Scope

This note examines whether the four bytes following the observed `0xB5`
manufacturer byte can be found in, or simply derived from, the serial number
printed on the tested calorMATIC 470f controller.

The full serial number and the complete observed four-byte value are deliberately
not stored here. They may identify a physical device or a paired radio network.

## Confirmed facts

- `0xB5` is the eBUS manufacturer identifier for Vaillant. It is not part of the
  controller's private serial-derived radio identity.
- The tested controller is a Danish VRC 470f. Its 10-digit article number is
  `0020108136`, which Vaillant's Danish manual identifies as VRC 470f DK.
- Vaillant documents the 28-character serial layout as follows:
  - characters 3-4: production year;
  - characters 5-6: production week;
  - characters 7-16: article number;
  - characters 17-20: place or plant of manufacture.
- The controller's information screen visually confirms that the same serial is
  presented in three lines of 6, 10, and 12 characters. The first line contains
  the fixed prefix plus production year/week, the second line is the complete
  article number, and the third line contains plant/production data and the
  final `N` suffix. This is display formatting, not a separate pairing ID.
- The controller and receiver have an explicit learning/pairing procedure. This
  proves that a learned radio association exists, but Vaillant does not publish
  the identifier encoding used in the RF frames.

## Comparison results

The complete private values were evaluated locally with
`hackrf-470f/analyze_identity.js`.

Both the calorMATIC controller serial and the boiler serial were tested. The
boiler label decodes to production year 2016, week 18, a 10-digit product
article number, a four-digit plant code, a six-digit production sequence, and
the final `N` suffix. The private digits are not retained in this document.

| Test | Result |
| --- | --- |
| Direct hexadecimal text in the serial | No match |
| Reversed-byte hexadecimal text in the serial | No match |
| Packed BCD representation of serial digits | No four-byte match |
| Big-endian or little-endian integer against documented decimal fields | No match |
| CRC-32 of every contiguous serial substring and reversed substring | No match |
| FNV-1a-32 of every contiguous serial substring and reversed substring | No match |
| DJB2-32 of every contiguous serial substring and reversed substring | No match |
| First or last 32 bits of MD5, SHA-1, or SHA-256 of the full serial | No match |
| Exact public web and GitHub code search | No relevant match |

One byte of the observed value also occurs as one packed-BCD byte in the
controller serial. That is only an isolated 8-bit coincidence and is not
evidence of derivation.

The boiler comparison has one different numerical coincidence: production week
18 is `0x12` when represented as an ordinary binary byte. This equals one byte
of the observed four-byte field. The adjacent production year 2016 would be
`0x10`, which is absent, and no article-number, plant-code, sequence, model, or
suffix field matches. The isolated `0x12` is therefore not sufficient evidence
for a date-derived identity.

Common CRC-32, FNV-1a-32, DJB2-32, MD5, SHA-1, and SHA-256 edge tests were also
run over both complete serials in both orders with several separators. No match
was found.

These negative tests do not rule out a proprietary hash, encrypted derivation,
factory-programmed random value, or value learned during pairing.

## Interpretation

The RF frames observed so far share this structure:

```text
0xB5 <four-byte-common-field> <changing-family-or-source-byte> ...
```

The four-byte field remains constant while the following byte changes between
logical frame families. The most plausible current interpretation is therefore:

1. installation, radio-network, or pairing identifier;
2. receiver or controller hardware identifier;
3. proprietary serial-derived identifier;
4. unrelated fixed protocol constant.

This ranking is an inference from the captures, not a published Vaillant protocol
definition. The available evidence does **not** support describing the field as
the controller serial number.

## Decisive verification plan

1. Passively capture frames from a second independent VRC 470f installation.
   A different four-byte field would disprove the fixed-protocol-constant theory.
2. Compare controller and receiver replacement scenarios only if naturally
   available during service. This can distinguish controller ID from receiver or
   installation ID.
3. Capture a deliberate re-pairing sequence only with explicit owner approval and
   a recovery plan. If the field changes after pairing, it is pairing/network
   state; if it does not, it is more likely factory-derived hardware identity.
4. Keep decoding passive and read-only. Do not transmit, pair, reset, or alter
   heating safety functions as part of identity research.

## Reproducible local check

Run this locally without committing the command history or output containing
private values:

```sh
node hackrf-470f/analyze_identity.js '<private-serial>' '<private-id32>'
```

The tool reports only match booleans, lengths, and match counts. It does not echo
the supplied serial number or four-byte value.

## Sources

- [ebusd configuration: Vaillant manufacturer 0xB5](https://github.com/john30/ebusd-configuration/blob/master/README.md)
- [Vaillant Danish calorMATIC 470f manual: article 0020108136](https://vaillant.dk/lokale-billeder/dokumenter/manualer/0020124622-00-52206.pdf)
- [Vaillant serial-number field definition](https://www.vaillant.co.uk/product-images/0020239012-02.pdf.pdf)
- [Vaillant calorMATIC 470f installation manual: radio learning procedure](https://kontakt.vaillant.de/documents/download/80130/)
- [Earlier VRT 340f reverse engineering, useful only as historical context](https://github.com/kainhofer/vaillant-calormatic340f)

