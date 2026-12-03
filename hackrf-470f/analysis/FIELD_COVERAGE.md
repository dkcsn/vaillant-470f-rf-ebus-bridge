# Passive F47 field coverage

598 decoder frames across 15 files. F47 register counts below require destination 0x15.

364 address-only mentions cover 24 distinct addresses. 26 value-bearing frames cover 7 distinct addresses. A value-bearing frame records what was sent. It does not confirm the receiver applied it.

B515 schedule frames: 0. B516/02 weather frames to 0x16: 2.

| Register/offset | Model | Address mentions | Frames carrying a value |
| --- | --- | ---: | ---: |
| 00/00 | RoomTemp | 0 | 0 |
| 01/00 | GlobalSystemOff | 0 | 0 |
| 02/00 | StatusDcf | 0 | 0 |
| 04/00 | DcfIsValid | 0 | 0 |
| 0B/00 | TestVarActivateFunction | 0 | 0 |
| 0C/00 | Hc2HolidayPeriodIsActive | 0 | 0 |
| 0D/00 | Hc2BankHolidayPeriodIsActive | 0 | 0 |
| 0E/00 | StartEepromUpdate | 0 | 0 |
| 0F/00 | EepromUpdateActive | 0 | 0 |
| 10/00 | FactoryTestActive | 0 | 0 |
| 11/00 | Hc1HolidayStartPeriod | 0 | 0 |
| 12/00 | Hc1HolidayEndPeriod | 0 | 0 |
| 13/00 | Unmapped | 16 | 0 |
| 15/00 | RoomTempOffsetSelfWarming | 0 | 0 |
| 16/00 | LanguageVariant | 15 | 1 |
| 17/00 | CountryVariant | 0 | 0 |
| 18/00 | HydraulicMap | 0 | 0 |
| 1A/00 | FrostOverRideTime | 0 | 0 |
| 1B/00 | Hc2OPMode | 0 | 0 |
| 1C/00 | Hc2SFMode | 0 | 0 |
| 21/00 | Hc1BankHolidayStartPeriod | 0 | 0 |
| 22/00 | Hc1BankHolidayEndPeriod | 0 | 0 |
| 23/00 | Hc2HolidayStartPeriod | 0 | 0 |
| 24/00 | Hc2HolidayEndPeriod | 0 | 0 |
| 25/00 | Hc2BankHolidayStartPeriod | 0 | 0 |
| 26/00 | Hc2BankHolidayEndPeriod | 0 | 0 |
| 27/00 | Hc1DayTemp | 0 | 0 |
| 2A/00 | Hc1FloorPavementDryingTemp | 0 | 0 |
| 2D/00 | ADCValueTempabove | 0 | 0 |
| 2F/00 | Hc1OPMode | 0 | 0 |
| 30/00 | Hc1NightTemp | 0 | 0 |
| 31/00 | Hc1HeatCurve | 0 | 0 |
| 32/00 | Hc2TempDesiredB50418 | 0 | 0 |
| 33/00 | MonitorCurrentIPart | 0 | 0 |
| 34/00 | Hc1RoomTempSwitchOn | 0 | 0 |
| 35/00 | Hc1MinimalFlowTempDesired | 0 | 0 |
| 38/00 | Hc1FloorPavementDryingDay | 0 | 0 |
| 3A/00 | Hc1HcType | 9 | 0 |
| 3B/00 | Hc1SummerOffset | 0 | 0 |
| 3C/00 | Hc1QuickVetoTemp | 0 | 0 |
| 3E/00 | Hc1ActualFlowTempDesired | 0 | 0 |
| 3F/00 | HcName1 | 14 | 1 |
| 3F/08 | HcName2 | 10 | 1 |
| 40/00 | Hc1HolidayRoomTemp | 0 | 0 |
| 41/00 | Hc1PreCutOffActive | 0 | 0 |
| 42/00 | HwcOPMode | 0 | 0 |
| 44/00 | HwcTempDesired | 0 | 0 |
| 46/00 | HwcLoadingOffset | 0 | 0 |
| 47/00 | HwcPressLowpostrunningtime | 0 | 0 |
| 48/00 | HwcParallelLoading | 0 | 0 |
| 49/00 | HwcLegioStartDay | 0 | 0 |
| 4A/00 | HwcLegioStartTime | 0 | 0 |
| 4B/00 | HwcCircuitActive | 19 | 0 |
| 4C/00 | Unmapped | 16 | 0 |
| 4D/00 | Hc1AutoOffMode | 18 | 0 |
| 4E/00 | ADCValueTempbelow | 0 | 0 |
| 4F/00 | ContinuosHeating | 0 | 0 |
| 50/00 | PreheatingTime | 0 | 0 |
| 51/00 | PreStopTime | 0 | 0 |
| 52/00 | ExcessTemp | 0 | 0 |
| 53/00 | SummerWinterTimeAdjust | 0 | 0 |
| 54/00 | PhoneNumber | 15 | 1 |
| 55/00 | KeyCodeforConfigMenu | 22 | 0 |
| 56/00 | B51000M9TappingSetMon | 0 | 0 |
| 57/00 | RoomTempCorrection | 15 | 0 |
| 58/00 | OutsideTempOffset | 1 | 0 |
| 59/00 | MaintenanceDate | 0 | 0 |
| 5A/00 | LcdContrastValue | 17 | 6 |
| 5C/00 | VR81ActiveForHc1 | 16 | 0 |
| 5D/00 | Hc1SFMode | 0 | 0 |
| 5E/00 | InstallAssistant | 20 | 0 |
| 5F/00 | ActualWeekday | 0 | 0 |
| 60/00 | Time | 0 | 0 |
| 61/00 | Date | 0 | 0 |
| 62/00 | OutsideTemp | 0 | 0 |
| 63/00 | ActualRoomTempDesiredHc1 | 0 | 0 |
| 65/00 | B51000M7OpModeMonitor | 0 | 0 |
| 66/00 | B51000M10HwcFlowSetMon | 0 | 0 |
| 67/00 | B51000M12DisableBitsMon | 0 | 0 |
| 68/00 | B51000M14Monitor | 0 | 0 |
| 6C/00 | SolModuleDetected | 19 | 0 |
| 6D/00 | HcMc1Detected | 12 | 0 |
| 6F/00 | ACTOstorDetected | 16 | 0 |
| 70/00 | BMUB51101ErrorStatus | 0 | 0 |
| 71/00 | BMUB51101StorageTemp | 0 | 0 |
| 73/00 | LegioProtectActive | 0 | 0 |
| 74/00 | VR81Detected | 0 | 0 |
| 75/00 | BMUB51101HwcState | 2 | 0 |
| 76/00 | VF1 | 0 | 0 |
| 77/00 | BMUB51101BoilerFlowTemp | 0 | 0 |
| 78/00 | ClockSwitchSummerWinterDone | 0 | 0 |
| 7A/00 | EnermanState | 0 | 0 |
| 7B/00 | B51000TempDesiredLoadingPump | 0 | 0 |
| 7D/00 | HcMc1ConfigCPLP | 0 | 0 |
| 7E/00 | PumpBlockingTimeMax | 0 | 0 |
| 7F/00 | HcMc1CPLPState | 0 | 0 |
| 80/00 | DisplayedRoomTemp | 0 | 0 |
| 81/00 | CirPump | 0 | 0 |
| 82/00 | Hc1Pump | 0 | 0 |
| 83/00 | CPLPLast24started | 0 | 0 |
| 84/00 | Hc1PumpLast24started | 0 | 0 |
| 85/00 | Hc2HcType | 14 | 0 |
| 86/00 | HwcActualTempDesired | 0 | 0 |
| 87/00 | BMUFlowTempOrVF1 | 0 | 0 |
| 89/00 | FrostProtectStateMonitor | 0 | 0 |
| 8A/00 | FrostProtectionRequiredMonitor | 0 | 0 |
| 8B/00 | Hc1PreOrContinuosHeatingActive | 0 | 0 |
| 8C/00 | CalculatedKickStopTime | 0 | 0 |
| 8D/00 | B51000M8HeatFlowSetMonitor | 0 | 0 |
| 8F/00 | FrostProtectDelayMonitor | 0 | 0 |
| 90/00 | ChimneySweepModeActive | 0 | 0 |
| 91/00 | PumpEnergySaveStateMonitor | 0 | 0 |
| 92/00 | PumpEnergySaveCalculatedTimeMonitor | 0 | 0 |
| 93/00 | HwcLoadingIn430Active | 0 | 0 |
| 94/00 | ActoSTOROPMode | 0 | 0 |
| 96/00 | DisplayedHc1RoomTempDesired | 0 | 0 |
| 9E/00 | DisplayedHwcStorageTemp | 0 | 0 |
| 9F/00 | MonitorEEpromInconsCnt | 0 | 0 |
| A7/00 | VR81ActiveForHc2 | 20 | 0 |
| B3/00 | V430PluggedIn | 0 | 0 |
| B4/00 | ContactName | 18 | 1 |
| B7/00 | HydraulicSwitch | 0 | 0 |
| B8/00 | OpModeEffect | 20 | 0 |
| BB/00 | ASCDetected | 20 | 0 |
| C0/00 | RoomTempUpper | 0 | 0 |
| C1/00 | RoomTempLower | 0 | 0 |
| CA/00 | Unmapped | 0 | 15 |

| Destination | Primary/secondary | Frames |
| --- | --- | ---: |
| 08 | B5/11 | 8 |
| 15 | B5/09 | 389 |
| 15 | B5/13 | 1 |
| 15 | B5/16 | 186 |
| 16 | B5/16 | 2 |
| 26 | B5/04 | 6 |
| 26 | B5/09 | 4 |
| 26 | B5/13 | 2 |

## Reproduce the capture audit

Run from the project root with the archived 2 MS/s IQ captures present. The decoder verifies the RF checksum. Repeated frames count as separate observations.

```sh
capture_csv=$(mktemp -d)
cc -O3 -Wall -Wextra hackrf-470f/decode_cc1101.c -o "$capture_csv/decoder" -lm
for iq in hackrf-470f/maalinger/*.cs8; do
    "$capture_csv/decoder" "$iq" --weak > "$capture_csv/${iq##*/}.csv"
done
python3 hackrf-470f/field_coverage.py "$capture_csv"
```

The earlier packet catalog documents the original decoder pass. This audit uses the weak-signal pass on the same recordings. An empty row means the decoder found no matching frame in this capture set.
