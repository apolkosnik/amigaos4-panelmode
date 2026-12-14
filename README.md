# PanelMode: native panel resolution for AmigaOS 4 on PowerBook G4s

`PanelMode` is a Shell command that finds out the size of a PowerBook
G4's built-in flat panel and sets AmigaOS up to use it: it makes the
Radeon monitor file offer that mode and makes it the Workbench screen
mode. Run from `S:Startup-sequence`, it does this at every boot, so the
same system disk works on PowerBooks with different panels and on
machines without one.

**Status:** experimental. Run on one 17" PowerBook G4 (PowerBook5,7,
Mobility Radeon 9700, 1440 x 900 panel) with AmigaOS 4.1: the mode is
detected, offered by the driver after the next boot, and Workbench
comes up in it. Not tested: other PowerBooks, and a machine without a
panel (the fallback below).

## How it works

The Radeon's flat panel registers hold the panel's size:

| Register | Field | Meaning |
|---|---|---|
| `FP_HORZ_STRETCH` (0x28c) | bits 16-24 | width / 8 - 1 |
| `FP_VERT_STRETCH` (0x290) | bits 12-22 | height - 1 |
| `LVDS_GEN_CNTL` (0x2d0) | bit 0 | the panel output is on |

On the PowerBook5,7 they read 0x06B308E4, 0x06383AAB and 0x000DFFA5:
1440 x 900, panel on. The field positions were worked out from these
values on that machine (the low 12 bits of the two stretch registers
are the scaling ratios for the 800 x 600 mode it was running, which
fits). Apart from `NOSCALE`, `PanelMode` only reads the graphics chip.

## Use

| Command | What it does |
|---|---|
| `PanelMode` | prints the three registers and the size |
| `PanelMode MONITOR=DEVS:Monitors/Radeon` | adds the tooltype `MODE=<w>x<h>@60` to the monitor file and raises `HSYNCMAX` to 60000 if it is lower. The icon is written only if something changes. The driver reads the file at `LoadMonDrvs`, so a mode added now is offered from the next boot on |
| `PanelMode PREFS [DEPTH=n]` | runs `C:BuildScreenModePrefs <w> <h> <n> DEFAULT` (16 unless given) |
| `PanelMode NOSCALE` | turns the panel scaler off: clears the enable bits and the ratios in the two stretch registers and keeps the size fields, so the current mode is shown pixel for pixel. The only switch that writes to the chip. A stopgap for a machine whose size fields are wrong (seen on one 15" PowerBook: 1440 x 900 in the registers, a 1280 x 854 panel, every scaled mode cut off at the right and the bottom): set the panel's real mode by hand and run `PanelMode NOSCALE` after Workbench has opened its screen. The driver sets the scaler again at the next mode change |

The return code is 5 (WARN) if there is no panel: no Radeon, the panel
output is off, or the size makes no sense.

In `S:Startup-sequence`, before `LoadMonDrvs`:

```
C:PanelMode >NIL: MONITOR DEVS:Monitors/Radeon
```

and after it, before `IPrefs`, in place of a fixed
`BuildScreenModePrefs` line:

```
C:PanelMode >NIL: PREFS DEPTH 16
If WARN
  C:BuildScreenModePrefs 800 600 16 DEFAULT
EndIf
```

The first boot with these lines adds the mode to the monitor file but
still comes up in the old mode, because the driver had not loaded the
new mode yet; from the second boot on Workbench opens at the panel's
size. Keep a copy of the monitor file's icon before the first run.

## Requirements

- AmigaOS 4.1 on a PowerBook G4 with an ATI Radeon. AmigaOS doesn't run
  on these machines as shipped; this was written for a kernel patched
  to boot them and to drive the panel, which is not public. Whether a
  mode shows a correct picture is up to that kernel and the Radeon
  driver, not to this command: try the mode with Test in
  Prefs/ScreenMode before putting `PREFS` into the boot script.
- `C:BuildScreenModePrefs` (on the AmigaOS 4.1 install CD under
  `Installation-Support`).

## Building

```
make CC=/path/to/ppc-amigaos-gcc
```

Copy `PanelMode` to `C:`.

## Licence

GPL-2.0-or-later, see [LICENSE](LICENSE).
