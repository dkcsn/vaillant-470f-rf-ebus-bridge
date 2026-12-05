# VRC 700 Cross-reference

The observed RF controller for this project is a **calorMATIC 470f (F47)**.
The multiMATIC VRC 700 (`15.700`) definition is nevertheless useful as a
semantic cross-reference: it confirms that several user-visible concepts are
shared across Vaillant controller generations.

It is not a wire-format substitute. A VRC 700 `@ext` value must never be
treated as an F47 register address without a captured F47 frame and an
independent display comparison.

Sources: [F47 TypeSpec](https://raw.githubusercontent.com/john30/ebusd-configuration/master/src/vaillant/15.f47.tsp) and [VRC 700 TypeSpec](https://raw.githubusercontent.com/john30/ebusd-configuration/master/src/vaillant/15.700.tsp), both from the public [ebusd configuration repository](https://github.com/john30/ebusd-configuration).

## What can be reused

The current upstream definitions share these exact semantic model names:

| Shared concept | F47 use in this bridge | How it helps |
| --- | --- | --- |
| `FrostOverRideTime` | Candidate `0x1A/0x00` | Identifies the display's frost-delay value as a useful test target. |
| `Hc1ActualFlowTempDesired` | Candidate `0x3E/0x00` | Maps to calculated flow temperature for heating circuit 1. |
| `Hc1AutoOffMode` | Candidate `0x4D/0x00` | Maps to the lowering/auto-off setting. |
| `Hc1HeatCurve` | **Observed** `0x31/0x00`, `curve` | The observed raw value `0x0041` decodes to 0.65 and matches the displayed heat curve. |
| `Hc1RoomTempSwitchOn` | Candidate `0x34/0x00` | Maps to room-influence mode. |
| `HwcParallelLoading` | Candidate `0x48/0x00` | Maps to hot-water parallel loading. |
| `HwcTempDesired` | Candidate `0x44/0x00` | Maps to the displayed desired hot-water temperature. |
| `KeyCodeforConfigMenu` | Candidate `0x55/0x00`, sensitive | Confirms an installer-menu code exists; it is never exported. |
| `MaintenanceDate`, `Date`, `Time`, `GlobalSystemOff`, `ContinuosHeating`, `OpModeEffect` | Candidates | Useful names for a future all-values model, but not yet RF-decoded. |

The companion command is reproducible and deliberately compares names rather
than extension numbers:

```sh
python3 hackrf-470f/compare_controller_models.py 15.f47.tsp 15.700.tsp
```

On the referenced revisions it reports 14 shared model names.

## Why raw addresses cannot be copied

The two profiles encode the same ideas through different message bases and
types. For example, both define `HwcTempDesired`, but F47 defines it as direct
register `0x44/0x00` with type `temp1`; VRC 700 defines it below its hot-water
base (`MF 24 02 ...`) at extension `0x04` with type `tempv`. Likewise, F47
uses direct `0x31/0x00` with type `curve` for `Hc1HeatCurve`, whereas VRC 700
uses a heating-circuit base and extension `0x0F` with type `EXP`.

The divergence at F47 `0x54/0x00` is a practical guardrail: it is the F47
installer phone-number field, while VRC 700 assigns its `0x54` extension to a
hot-water energy statistic inside a different base. The bridge observed a
text write at F47 `0x54/0x00`, independently confirming the F47 profile. The
text content is deliberately not recorded in this document or exported by the
firmware.

## Current 470f test priorities

The values recorded from the controller form a high-value, low-risk read-only
test matrix. Test one value at a time and restore it immediately:

| Display value | F47 candidate | Expected F47 representation |
| --- | --- | --- |
| Frost delay | `1A/00` | `hours` |
| Circuit 1 night temperature | `30/00` | `temp1` (one byte, 0.5 °C) |
| Circuit 1 heat curve | `31/00` | `curve` (little-endian / 100) |
| Circuit 1 calculated flow temperature | `3E/00` | `temp1` |
| Hot-water desired temperature | `44/00` or `86/00` | `temp1` |
| Hot-water loading offset | `46/00` | `calibration1` |
| Hot-water parallel loading | `48/00` | `onoff` |
| Legionella day and time | `49/00`, `4A/00` | weekday / time |
| Hot-water circuit active | `4B/00` | `yesno` |
| Circuit 1 auto-off mode | `4D/00` | enumerated byte |
| Maximum pump blocking time | `7E/00` | minutes |
| Circulation-pump state | `81/00` | `yesno` |
| Hot-water actual target / storage temperature | `86/00`, `9E/00` | `temp1` |
| External flow sensor / boiler flow | `87/00` | `tempsensor` |

`WaterPressure` is documented in the VRC 700 profile, but not in the F47
controller map. Treat it as a potential **wired eBUS / boiler** value, not an
RF field, until an F47 RF frame demonstrates otherwise.
