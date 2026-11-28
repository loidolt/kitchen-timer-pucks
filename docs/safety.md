# Safety

This project charges a LiPo cell. The charge settings are written for a 200 mAh cell; if
yours differs, change them in `firmware/components/board/board_pmic.cpp` before flashing.
Don't leave charging cells unattended until you have checked the
[Phase 0 power items](hardware-test.md#pwr). The software comes with no warranty (see
[LICENSE](https://github.com/loidolt/kitchen-timer-pucks/blob/main/LICENSE)).

## Charging

- Charge current is **100 mA** (0.5C for the 200 mAh cell). The firmware writes the charge
  registers itself and reads each one back at every boot; if one does not stick it switches
  charging off and logs `CHARGER NOT CONFIGURED` (the bring-up Info page then shows the PMIC
  as failed). The Power page shows the value read back from the PMIC. It must say
  `100 mA, 4200 mV` in white. If it is red, unplug the battery and do not charge it.
- XPowersLib's own charge setters are not used: the vendored copy's
  `setChargerTerminationCurr()` overwrites the charge current
  ([VENDORED.md](https://github.com/loidolt/kitchen-timer-pucks/blob/main/firmware/components/VENDORED.md)).
- **Never flash Waveshare's `90_axp2101_pmu` example onto a puck.** It sets 400 mA (2C).

## Emergency off

Holding PWR for 10 s is a hardware power-off (AXP2101), kept as an emergency off.
