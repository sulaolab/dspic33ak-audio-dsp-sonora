# dspic33ak-audio-dsp-sonora

<img src="images/sonora_bench.jpg" alt="EV74H48A dsPIC33AK Curiosity Platform with two WM8904 mikroBUS codec boards (A and B), PKOB4 USB attached, and audio in/out cabled to codec A and B" width="600">

A multichannel audio DSP application and reference implementation for the
Microchip dsPIC33AK family. It boots the clock tree, brings up two WM8904
codecs over I2S/TDM, runs an audio processing graph (or a bidirectional
asynchronous sample-rate converter), and exposes everything over a serial
console you can drive by hand while the audio keeps running.

*Sonora* is the project name. The repository is a complete MPLAB X project: no
generated application source, no external project templates, no vendor
configurator step. (One exception, noted where it matters below:
`resident_bootloader.X`'s *project* is generated from a manifest so the two
cannot drift — the source it builds is hand-written like everything else.)

> **Hardware note.** The WM8904 codec board's EasyEDA design files are
> published separately in
> [sulaolab/EasyEDA-WM8904-mikroBUS](https://github.com/sulaolab/EasyEDA-WM8904-mikroBUS).
> The [Hardware](#hardware) section below shows the board this project assumes
> and describes how it attaches to the Curiosity Platform.

**New here? Read [Quick start](#quick-start) and build `Classic 1`.** That is
the project reference and the one-codec Classic default: one WM8904 on
MikroBUS-A, one clock domain, and a DSP chain you can hear and switch on and off
from the console. AK512 Classic 1 is codec-only by default (no PWM output);
see [PWM audio](#pwm-audio) for the optional MPQ6612A PWM output and how to
enable it.

## What is in the box

- **Audio transport** — I2S and TDM over a reusable dsPIC33AK SPI/I2S/TDM HAL,
  with codec-master and dsPIC-master clock topologies both supported.
- **Classic DSP chain** — biquad/IIR and FIR filters, bass enhancement,
  de-essing, stereo widening, sample delay, reverb, a DRC cascade, and
  tone/synth/AVAS generators. Every block is switchable at run time.
- **ASRC** — a bidirectional, independent-clock-domain sample-rate converter
  with a drift servo, 16 independent channel states per direction, and an
  automatic anti-alias front end for low output rates.
- **Serial console** — every demo parameter, plus status and load telemetry, on
  a 230400 baud console over the on-board PKOB4 CDC port.
- **CMSIS integration** — CMSIS-DSP, plus CMSIS-Driver USART/I2C/SAI
  implementations over the native HALs.
- **Host-side tooling** — PowerShell build/flash scripts and Python analysis
  utilities, both self-contained in the tree.

## Hardware

| Item | Detail |
| --- | --- |
| MCU board | EV74H48A dsPIC33AK Curiosity Platform |
| Devices | `dsPIC33AK512MPS512` (full feature set), `dsPIC33AK128MC106` (reduced) |
| Codec boards | Two WM8904 mikroBUS boards, in the platform's two mikroBUS slots (AK512 only — AK128 initializes MikroBUS-A alone) |
| Programmer | On-board PKOB4 (also carries the console CDC port) |
| Console | 230400 8N1 on the PKOB4 CDC virtual COM port |

Every configuration in this repository assumes this codec board:

<img src="https://raw.githubusercontent.com/sulaolab/EasyEDA-WM8904-mikroBUS/main/WM8904_mikroBUS_04/WM8904_mikroBUS_04_front.png" alt="WM8904 mikroBUS codec board, rev.04, front" width="380">

An in-house design: a WM8904 with its own 12.288 MHz crystal and a mikroBUS
footprint. Each WM8904 answers I2C at the same fixed address; the two boards
are told apart by wiring, not addressing — each is meant to sit on its own
I2C controller (MikroBUS-A and MikroBUS-B on independent physical buses), a
hardware precondition covered below. Each board can either take its master
clock from its own crystal (codec-master topology) or be clocked by the
dsPIC (dsPIC-master topology); which one applies is chosen by a jumper on the
board and by the build profile. Its EasyEDA design files are published
separately:
**[sulaolab/EasyEDA-WM8904-mikroBUS](https://github.com/sulaolab/EasyEDA-WM8904-mikroBUS)**
(CC0-1.0) — the board above is rev.04, the revision built and verified on
hardware.

Three facts worth knowing before you debug silence:

- A codec-master profile needs the crystal jumper fitted on the board that is
  supposed to be the master. With no master clock the transport starts but no
  bit clock is produced.
- The first run after a fresh flash starts from a cold codec. Codec register
  state is only fully known after the initialization sequence completes; judge
  audio quality from the second run onwards.
- **Every dual-codec profile (`Classic 2`, `Classic DRC`, `Classic USB`,
  `Classic 96k`, and `ASRC *`) expects both WM8904 boards physically present,
  on independent I2C buses.** There is no runtime
  detection of a missing or bridged second codec — a build that declares two
  codecs and gets an unanswering WM8904-B fails its codec-apply step, prints
  what to check, and stops (it does not retry forever). Two supported hardware
  arrangements are:
  - Fit both boards in the Curiosity Platform's two mikroBUS slots, and
    **depopulate the Curiosity Platform's own A/B I2C bridge resistors
    (R38/R39)** — the platform ships with them fitted, which puts both
    mikroBUS I2C buses on the same wire. With them removed, MikroBUS-A and
    MikroBUS-B are independent I2C buses, which is what every dual-codec
    profile assumes.

    This is board rework, and the platform's own documentation covers both
    states: *Using the I2C bus*, section 2.2 and Figure 2-1 "I2C Bus Connect",
    in the Curiosity Platform Development Board User's Guide (DS70005562).
    R38 and R39 are 0 Ohm 0603 links; R38 ties `P6_mkB_B_XPRO1_SCL` to
    `P67_mkB_A_USB_SCL` and R39 ties `P4_mkB_B_XPRO1_SDA` to
    `P65_mkB_A_USB_SDA`, which is how to confirm you have the right two parts
    before touching them. Removing them also separates P6 from P67 and P4 from
    P65 as DIM pins, and regroups the platform's I2C features into two buses:
    MikroBUS-A with the I2C-to-USB bridge on one, MikroBUS-B with XPRO1 on the
    other. The Classic 1 PWM output uses independent XPRO1 PWM/control nets,
    not this I2C bus. This project does not use the I2C-to-USB bridge, so that
    regrouping costs it nothing.

    With a single WM8904 there is no codec-address collision, so R38/R39 do
    not need to be removed for address separation.

    <img src="images/curiosity_platform_r38_r39.png" alt="Curiosity Platform layout, zoomed between the MikroBUS-A and MikroBUS-B headers: the 0 Ohm links R38 and R39 sit in the right-hand column, the 2 kOhm parts R34 and R35 in the left-hand column" width="520">

    **The two to remove are R38 and R39 — the right-hand column above**, next to
    the MikroBUS-B header, opposite the A header's `P67/SCL` and `P65/SDA` pins.
    The pair immediately to their left, **R34 and R35, are 2 kOhm and are not
    part of the bridge — leave them fitted.** The board's silkscreen names all
    four.
  - `Classic 1` is the single-WM8904 default. **Put that board in
    MikroBUS-A** and set its jumper to the *Jumper A* column of
    [the profile table](#the-profiles-you-are-likely-to-want) (XTAL for
    `Classic 1`). Its default `APP_REQ_MIKROB_WM8904=0` drops MikroBUS-B / SPI2.
    All other Classic presets and every ASRC preset require two boards; a
    `APP_REQ_MIKROB_WM8904=0` override for one of them is a compile-time error.

## Prerequisites

| Tool | Version used by this project |
| --- | --- |
| MPLAB X IDE | Any release that supports the XC-DSC toolchain (IDE is optional; see below) |
| XC-DSC compiler | 3.31.01 |
| Device pack | `dsPIC33AK-MP_DFP` 1.5.269 |
| PowerShell | 7 (`pwsh`) — the build scripts are PowerShell |
| Python | 3.11+ — required by `build.ps1` to produce the delivery artifacts (`SERIAL_UPDATE_PACKAGE` / `FACTORY_IMAGE`), and used by the host-side analysis tools under `tools/` |

Flashing and resetting the board uses the on-board PKOB4. You can do it by
hand from MPLAB X, or from the command line with the flash/reset
helper shipped in `buildtools/_flash_reset_tools/` — three self-contained
executables that need no .NET runtime, but do drive an installed MPLAB X. See
[`buildtools/README.md`](buildtools/README.md).

Two notes on the toolchain that save time later:

- **The command line is the supported build path.** MPLAB X is fully usable for
  editing, debugging and stepping, and a Clean and Build from the IDE works —
  but release artifacts, the resident-bootloader combination and the
  downloadable update image are produced only by the scripts in `buildtools/`.
- **XC-DSC builds are not byte-reproducible.** Section names are randomised, so
  two builds of identical sources produce different hex and object hashes.
  Compare behaviour and map contents, never hashes.

## Quick start

```powershell
# 1. A fresh clone builds AK512 / Classic 1 by default.
.\buildtools\build.ps1              # -Full for a clean rebuild

# To choose a different profile, run the interactive menu with no arguments...
.\buildtools\switch_config.ps1

# ...or script the same three choices directly, then build it:
.\buildtools\switch_config.ps1 -SerialUpdateSupport Yes `
                               -Device dsPIC33AK512MPS512 `
                               -Profile 'Classic 1'
.\buildtools\build.ps1              # -Full for a clean rebuild
```

**Program the board.** The command-line build generates a verified factory
HEX containing the resident bootloader, application and manifest. Run
`.\buildtools\flashauto.ps1` to program that ROM image through PKOB4.
For manual MPLAB X programming, program `resident_bootloader.X`, then
`dspic33ak_audio_dsp.X`, in that order. Both projects must target the same
device. Serial-update applications need the resident bootloader to start;
the application HEX alone is not a complete programmable image.
See ["IDE-only path"](#ide-only-path-first-boot--learning) below for
the click-through version, or run `.\buildtools\flashauto.ps1` to do the same
two-image program-and-reset from the command line.

Then open the PKOB4 CDC port at **230400 8N1**. The banner prints the profile
and the build, `?` prints the console grammar and module-letter legend, and
the `Classic 1` chain uses WM8904-A on MikroBUS-A. Dual-codec profiles use a
co-clocked pair: WM8904-A drives BCLK/FS and WM8904-B follows it.

The selection persists in `buildtools/active_build.json` (untracked), so a bare
`build.ps1` or `flashauto.ps1` later in the day follows what you chose. Every
script resolves paths against its own repository, not the current directory, so
these commands work from anywhere.

### PWM audio

AK512 Classic 1 is codec-only by default: `APP_PWM_OUTPUT` defaults to 0, so
no PWM route is enabled. Build with `-Define APP_PWM_OUTPUT=1` to enable the
common PCM-to-PWM HAL and an MPQ6612A board on upper XPRO1/J17 through an
ATMBUSADAPTER_XPRO adapter (with `APP_PWM_OUTPUT=1`, MikroBUS-B carries
processed L and XPRO1 carries processed R by default). MikroBUS-A remains the
WM8904 input/output either way; MikroBUS-B is available for another codec or
PWM board.
The XPRO1 PWM board uses IN1=EXT7, IN2=EXT15, nSLEEP=EXT5, nFAULT=EXT9 and
VISEN=EXT3. Check the board pin labels and supply before connecting speakers.

The firmware keeps a route asleep when its nFAULT presence check reads Low.
That includes an absent board or asserted fault; a High result does not prove
that the power stage supply is present. A missing PWM board reports a PWM
initialization warning while the WM8904 path remains available.

With `APP_PWM_OUTPUT=1`, both PWM routes are enabled by default:
MikroBUS-B carries processed L and XPRO1 carries processed R
(`-Define MPQ6612A_ENABLE_MIKROB=1` selects the MikroBUS-B route explicitly).
Each populated route can run independently.
MikroBUS-B PWM conflicts with WM8904-B, and XPRO1 PWM conflicts with USB
audio input; incompatible combinations are rejected at compile time.
AK128, ASRC and other Classic profiles keep PWM audio disabled by default.

### IDE-only path (first boot / learning)

For a first hands-on boot without touching a script, MPLAB X alone can build
and flash both halves of a serial-update image:

1. Open `resident_bootloader.X` and `dspic33ak_audio_dsp.X` in MPLAB X.
2. Select a configuration **on both projects, and make the two agree on the
   device**: `dsPIC33AK512_RESIDENT_BOOT` on `resident_bootloader.X`, and
   `dsPIC33AK512_CLASSIC_SERIAL_UPDATE` (or `..._ASRC_...`) on the application
   project — or, on the AK128, `dsPIC33AK128_RESIDENT_BOOT` with
   `dsPIC33AK128_SERIAL_UPDATE`. Nothing cross-checks
   the two projects, so an AK512 application paired with an AK128 boot image is
   a silent mistake. Clean and Build both projects.
3. Program `resident_bootloader.X`, then `dspic33ak_audio_dsp.X`, via
   PKOB4 — in that order. Their linker scripts place them in disjoint flash
   regions on purpose (that separation is what makes the resident-bootloader
   design work at all); verified working end to end on AK512/Classic.
4. Reset the board.

**If you skip the boot image**, the current serial-update application is
incomplete: its reset target belongs to the resident bootloader region.
Programming the application HEX alone can report success while leaving the
board unable to start. Use the factory image or program both projects.

This is enough to see the board boot and talk on the console. It is **not**
how to produce anything you would ship, though: `resident_bootloader.X` is a
generated, debug-only project — the resident bootloader you'd actually deliver
comes from `build_resident_bootloader.ps1`, which stamps a commit hash into
the image that a manual IDE build does not. See `buildtools/README.md`'s
"Support scope: command line vs MPLAB X" section for the full script-vs-IDE
breakdown.

## Choosing a build

`switch_config.ps1` asks up to three questions and derives everything else:

1. **Serial update support** — resident bootloader plus serial firmware
   update, or a standalone application flashed directly. As of 2026-08-15,
   every shipped configuration on both devices is serial-update-only (the
   standalone configurations were deleted), so this question is now skipped
   rather than asked — `-SerialUpdateSupport` still accepts `Yes` explicitly,
   and `No` is rejected on both devices. See `buildtools/README.md` for the
   full history.
2. **Target device** — `dsPIC33AK512MPS512` or `dsPIC33AK128MC106`.
3. **Application profile** — the feature set.

The MPLAB configuration is *not* one of the three: it is derived from the
device and the profile, because those two already determine it.

Profiles are grouped by tier so the default menu stays short. `-Advanced` adds
profiles that need extra hardware or a measurement setup; `-All` also shows the
internal ones used for development, comparison and load checks. `-Profile
<name>` selects any profile regardless of tier.

```powershell
.\buildtools\switch_config.ps1 -List -All   # every profile with its tier
```

### The profiles you are likely to want

Each WM8904 board carries a jumper selecting its MCLK source: **XTAL** (the
board's own 12.288 MHz crystal drives MCLK — that board is the TDM/BCLK
master) or **BCLK** (the board's own BCLK pin is strapped to its MCLK). The
codec-A board also has **U16 (XTAL OUT)**, which puts A's crystal on the
MikroBUS `XTAL_OUT` pin. Set both boards' jumpers to match the profile
*before* flashing; a mismatched jumper is a silent-audio fault, not a build
error.

In the co-clocked dual-codec Classic profiles WM8904-B takes its MCLK from
the dsPIC on MikroBUS-B pin 3 (MCLK): A's `XTAL_OUT` when A is the master,
A's BCLK when the dsPIC is. B's own jumpers are then **all removed** ("none"
below). On a board revision that wires MikroBUS pin 3 to the codec, fitting
B's BCLK-MCLK strap shorts B's BCLK to that driven pin and BCLK disappears.
A missing B MCLK prints a `WM8904-B HAS NO MCLK` banner at boot.

| Profile | Jumper A | Jumper B | What it is |
| --- | --- | --- | --- |
| `Classic 1` | XTAL | — (not fitted) | **Start here.** Single codec on MikroBUS-A; WM8904-A drives BCLK/FS. |
| `Classic 1` + `APP_REQ_MIKROB_WM8904=1` | XTAL + U16 | none | Classic 1 with WM8904-B co-clocked from A (MCLK = A `XTAL_OUT` on MikroBUS-B pin 3). |
| `Classic 2` | BCLK | none | The same chain with the dsPIC driving BCLK/FS instead — neither codec is its own master (B's MCLK = A's BCLK on MikroBUS-B pin 3). |
| `Classic DRC` | XTAL + U16 | none | Co-clocked dual codec with a DF2T DRC cascade. |
| `Classic 96k` | XTAL + U16 | none | Non-USB 96 kHz, co-clocked dual codec. |
| `ASRC Codec BI` | XTAL | XTAL | The default, hardware-validated ASRC: WM8904-B is codec master on its own crystal, bidirectional A↔B — the only profile here where both boards run from their own crystals. |
| `ASRC dsPIC BI` | XTAL | BCLK | The same ASRC with the dsPIC as B's master instead of B's own crystal. |

Two Classic profiles take USB audio input (48 kHz and 96 kHz) and are marked
advanced because they need the USB connection wired up. The remaining ASRC
profiles are one-way routes, measurement captures, decimator studies and
kernel A/B candidates; they exist to reproduce specific results, not to be
demos.

`buildtools/README.md` documents every profile, what it guarantees, its
per-device availability, and the troubleshooting for when a build or a flash
does not behave. Classic configurations never compile ASRC application sources,
and vice versa.

## How the code is laid out

```text
apps/            which application, and its run-time behaviour
   |
audio_transport/ the transport runtime the applications share
   |
board/           Sonora hardware facts: pins, clock tree, codecs, LEDs, buttons
   |
hal_*/           peripheral HALs — portable across dsPIC33AK boards
cmsis_driver/    CMSIS-Driver USART / I2C / SAI over those HALs
```

Dependencies only ever point downwards. Board code states hardware facts and
never chooses application behaviour; HAL code knows nothing about Sonora.
That is what makes the HALs reusable, and it is checked rather than trusted.

| Path | Contents |
| --- | --- |
| `src/app/apps/` | The Classic and ASRC entries, their build variations, Classic's `classic/dsp/` blocks, shared audio utilities, and the selected-app contract. |
| `src/app/board/` | Sonora pin routing, TDM topology, clock policy, codec and peripheral device support. |
| `src/app/hal_*/`, `src/app/cmsis_driver/` | Peripheral HALs and the CMSIS-Driver layer over them. |
| `src/app/dspic33-cmsis-dsp/` | Vendored CMSIS-DSP for dsPIC33A. |
| `dspic33ak_audio_dsp.X/` | The MPLAB X project, for both supported devices. |
| `buildtools/` | Configuration switching, build, flash, reset, and the gate scripts. |
| `src/linker/` | Linker script for the serial-update memory map. |
| `docs_public/` | Public, reusable integration documentation — see `docs_public/README.md`. |
| `tools/` | Host-side analysis and packaging utilities (Python and PowerShell). |
| `src/tests/` | Host-side tests for the tooling and for bit-exactness fixtures. |

## Documentation

- [`docs_public/nora_hal_public_api.md`](docs_public/nora_hal_public_api.md) — the HAL API
  surface, and the conventions every HAL follows.
- [`docs_public/wm8904_codec_master_and_rates.md`](docs_public/wm8904_codec_master_and_rates.md)
  — the codec-master topology and the sample-rate handling that goes with it.
- [`docs_public/hal_timer_integration.md`](docs_public/hal_timer_integration.md) — integrating
  the timer HAL.
- [`docs_public/avas_type_ty_l1_line_model.md`](docs_public/avas_type_ty_l1_line_model.md) — the
  AVAS line-model engine: the clustered-carrier implementation, its cost, and its knobs.
- [`docs_public/avas_pitch_pot_design.md`](docs_public/avas_pitch_pot_design.md) — how the
  AVAS pitch trim shares the POT with the engine synth.
- [`docs_public/full_test.md`](docs_public/full_test.md) — the full-test procedure and its
  pass criteria.
- [`buildtools/README.md`](buildtools/README.md) — the build system in full.

## Results worth quoting

The ASRC path is the load-critical one, and its numbers are hardware
measurements rather than estimates. The default profile (M30/L128, Kaiser
β=11.3, `fc=0.464`) runs 16 independent channel states per direction; a
20-minute soak of the bidirectional 48 kHz case measured 76.6% TDM-active
occupancy, with the 8 kHz endpoint's worst window at 90.0%, and no misses or
saturated windows.

Two things that number does *not* say: the physical codec transport is TDM8,
so 16 channels is a processing-capacity result, and the absolute peak carries a
build-layout offset of a few microseconds — only deltas measured within one
build are comparable.

## License

Original SulaoLab contributions are licensed under
[MIT No Attribution](LICENSE) (MIT-0) — © 2026 SulaoLab. Vendored and adapted
third-party components keep their own licenses and use restrictions; see
[THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
