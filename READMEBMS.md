# Bionix BMS Firmware

Firmware for the STM32G030-based battery management board: **monitor first, control later**.

The MCU talks to a **MAX17320** fuel gauge/protector and an **LTC4162-F** charger over **separate I2C buses**, then reports status over UART. Full requirements live in [`BMS_FIRMWARE_SPEC.md`](BMS_FIRMWARE_SPEC.md); agent rules are in [`AGENTS.md`](AGENTS.md).

> **Hardware reality check**  
> The assembled PCB has **not** been powered, programmed, or validated.  
> A clean compile and passing mock tests do **not** mean the board is electrically safe.

---

## What’s working now (Milestone 1)

| Area | Status |
| --- | --- |
| Device presence / identity reads | Done (read-only) |
| Mockable I2C layer + host unit tests | Done |
| Bounded UART CSV logs (`BOOT`, `EVENT`) | Done |
| Config / NVM write APIs | Stubs only — always return `WRITE_DISABLED` |
| Measurement snapshot / placeholder `DATA` | Added; all readings unavailable until drivers are implemented |
| Live charging, balancing, thresholds, SOC calibration | **Not started** |

---

## System overview

```mermaid
flowchart LR
  subgraph Pack["4S LiFePO4 pack"]
    Cells["Cells + sense"]
  end

  subgraph Board["BMS PCB"]
    Gauge["MAX17320\ngauge / protector"]
    Charger["LTC4162-F\ncharger"]
    MCU["STM32G030K8T6"]
    LED["RGB LED\nPB0 / PB1 / PB2"]
  end

  PC["PC / logger\nUART 115200"]

  Cells --- Gauge
  Cells --- Charger
  Gauge -->|"I2C1\nPA9/PA10"| MCU
  Charger -->|"I2C2\nPA11/PA12"| MCU
  MCU -->|"USART1\nPB6/PB7"| PC
  MCU --> LED
```

Both ICs sit on **their own bus** — not a shared I2C line.

### Software layout

```mermaid
flowchart TB
  App["bms_app\nboot probe + 1 s retry"]
  Tele["telemetry\nbounded CSV queue"]
  Max["max17320\nStatus + DevName"]
  Ltc["ltc4162\nchem / state reads"]
  I2C["bms_i2c\ntransport API"]
  HAL["STM32 HAL\nhi2c1 / hi2c2"]
  Mock["Host mock I2C\nTests/"]

  App --> Max
  App --> Ltc
  App --> Tele
  Max --> I2C
  Ltc --> I2C
  I2C --> HAL
  I2C -.-> Mock
```

Application code lives under `BMS/`. CubeMX-generated `Core/` and `Drivers/` are left intact; edits to generated files stay inside `USER CODE` regions only.

---

## Pin map (verified against `.ioc`)

```text
                    STM32G030K8T6
                 ┌──────────────────┐
         Alert ──┤ PA1              │
     SMB Alert ──┤ PA3              │
     BMS Alert ──┤ PC6              │
                 │                  │
   MAX17320 SCL ─┤ PA9   I2C1       │
   MAX17320 SDA ─┤ PA10             │
                 │                  │
   LTC4162 SCL ──┤ PA11  I2C2       │
   LTC4162 SDA ──┤ PA12             │
                 │                  │
      UART TX ───┤ PB6   USART1     ├──► debug serial 115200 8N1
      UART RX ───┤ PB7              │
                 │                  │
      LED Red ───┤ PB0              │
    LED Green ───┤ PB1              │
     LED Blue ───┤ PB2              │
                 │                  │
         SWDIO ──┤ PA13             ├──► ST-LINK
         SWCLK ──┤ PA14             │
                 └──────────────────┘

  Clock: HSI 16 MHz
  SPI1 (PA4–PA7): optional header only — unused by BMS firmware
```

| Signal | Pins | Notes |
| --- | --- | --- |
| I2C1 → MAX17320 | PA9 SCL, PA10 SDA | Matches schematic |
| I2C2 → LTC4162 | PA11 SCL, PA12 SDA | CubeMX may label these `PA11 [PA9]` / `PA12 [PA10]` |
| Debug UART | PB6 TX, PB7 RX | 115200 8N1 |
| RGB LED | PB0 / PB1 / PB2 | Active polarity **unverified** on board |
| Alerts | PA1, PA3, PC6 | Rising edge, no pull; EXTI IRQ **not enabled** yet |
| Programming | PA13 / PA14 | SWD — keep available |

---

## Open assumptions (do not “fix” quietly)

1. **MAX17320 I2C address** — Spec table said 7-bit `0x6C` → HAL `0xD8`. Datasheet lists write-form `6Ch` / `16h`. Firmware uses HAL **`0x6C`** (main) and **`0x16`** (NV). Confirm with an I2C scan on first bring-up.
2. **I2C timing mismatch** — `.ioc` has `0x00503D58`; generated `i2c.c` uses `0x00100D14`. Left as generated; re-sync in CubeMX if needed.
3. **Alert polarity / LED polarity** — not measured on the real board yet.
4. **MAX17320 factory config** — **not** validated for this 4S LiFePO4 pack. The Bioenno pack may also have its own PCM/BMS; cell-tap access needs a separate check.
5. **Sense resistors** — schematic values coded for later use: R_CS **2 mΩ**, R_SNSB **4 mΩ**, R_SNSIN **8 mΩ** (unused in Milestone 1 math).
6. **LTC4162 chemistry** — probe expects `chem == 4` (FAD). Without charger input power, `cell_count` may read `0`; that alone is not treated as a hard fail.

---

## Build & test

### Host mock tests

Needs MSYS2 `gcc` and the CMake that ships with STM32CubeIDE (paths below match this machine).

```powershell
$cmake = "C:\ST\STM32CubeIDE_2.2.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.externaltools.cmake.win32_1.1.200.202605190741\tools\bin\cmake.exe"
$env:PATH = "C:\msys64\ucrt64\bin;C:\msys64\usr\bin;$env:PATH"

cd C:\Users\Brayd\Bionx\EE-Battery-Firmware
& $cmake -S Tests -B Tests/build-review -G "Unix Makefiles" -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe
& $cmake --build Tests/build-review

$ctest = "C:\ST\STM32CubeIDE_2.2.0\STM32CubeIDE\plugins\com.st.stm32cube.ide.mcu.externaltools.cmake.win32_1.1.200.202605190741\tools\bin\ctest.exe"
& $ctest --test-dir Tests/build-review --output-on-failure
# or: .\Tests\build-review\test_milestone1.exe
```

### STM32 target (CubeIDE)

1. Open this folder as the STM32CubeIDE project.
2. `BMS/` is already a source folder; `BMS/Inc` is on the include path (Debug + Release).
3. **Project → Build Project** (Debug).

Headless Debug build checked on 2026-11-21: **0 errors, 0 warnings** → `STM_Configs.elf`.
The application sources are discovered through the existing `BMS` source folder.
Debug and Release linker settings enable newlib-nano float formatting for DATA.

To regenerate build files and build without flashing, from the project root:

```powershell
& C:/ST/STM32CubeIDE_2.2.0/STM32CubeIDE/stm32cubeidec.exe `
  --launcher.suppressErrors -nosplash `
  -configuration "$PWD/Tests/ide-review-config" `
  -application org.eclipse.cdt.managedbuilder.core.headlessbuild `
  -data "$PWD/Tests/ide-review-workspace" `
  -import ([System.Uri]::new("$PWD/").AbsoluteUri) -build STM_Configs/Debug
```

---

## UART log format (Milestone 1)

Examples:

```text
BOOT,0.1.0,M1_readonly_monitor
EVENT,BOOT_PROBE,MAX17320 ok DevName=0x420A Status=0x0002
EVENT,I2C_FAIL,I2C1,0x6C,reg=0x21,status=NACK
EVENT,STATE,FAULT_SW_DIAG
```

Logs go through a **bounded queue**. If I2C fails in a storm, extra records are **dropped** (and counted) so monitoring does not stall.

---

## Placeholder measurements and DATA schema

`bms_measurements.h/.c` defines 21 fields with physical units in their enum names.
Initialization and boot reset every field to `NaN`, `INVALID`,
`BMS_ERR_NOT_IMPLEMENTED`, and `last_good_ms=0`. Zero is not a successful-read
timestamp for an invalid placeholder. No measurement reads or conversions have
been added. Existing raw identity/status probe results stay separate from the
measurement snapshot; they are not decoded protection evaluations.

Every 1000 ms, including during communication failure, the app queues six records:

```text
DATA,tick_ms,communication_state,measurements_ready,group,value,validity,error,last_good_ms,...
```

Each field contributes the four columns `value,validity,error,last_good_ms`.
Group layouts are fixed:

| Group | Fields, in order |
| --- | --- |
| CELLS | cell1 V, cell2 V, cell3 V, cell4 V |
| PACK | pack V, signed pack A |
| TEMPS | battery temp1 C, temp2 C, temp3 C, temp4 C |
| AUX | charger temperature C, SOC %, remaining mAh, SOH % |
| CHARGER | input V, input A, charge A |
| STATUS | raw gauge status, raw charger state, raw system status, protection flags |

State codes: STARTUP=0, IDLE=1, CHARGING=2, DISCHARGING=3, FAULT=4.
Validity codes: VALID=0, UNVERIFIED=1, INVALID=2, STALE=3.
Error codes follow `BMS_Status` in `bms_types.h`; NOT_IMPLEMENTED=10, OK=0.
For example, a placeholder PACK report is:

```text
DATA,1000,1,0,PACK,NaN,2,10,0,NaN,2,10,0
```

`measurements_ready` remains 0 for placeholders, even if communication state is
IDLE. The readiness helper checks required field validity, finite values and
read success; it does not evaluate hardware faults, thresholds or freshness.
Those checks belong to the next monitoring increment. Invalid/stale fields emit
`NaN`; future finite VALID/UNVERIFIED values can be formatted numerically.
SOC/SOH must remain UNVERIFIED until independently validated.

The existing 500 ms healthy probe and 1000 ms retry/two-success communication
recovery behavior is retained. There are no catch-up bursts after delayed service.
Records use the same bounded 16-entry queue, now with 192-byte lines. Under
overflow, individual group records may be lost; dropped records are counted by
`Telemetry_DroppedCount()`. UART delivery and timestamps are not a physical
sampling guarantee.

Host tests cover the original probe/recovery behavior plus placeholder reset,
readiness, complete DATA layouts, numeric/NaN output, bounded overflow, scheduling
with both responding and missing ICs, and tick rollover. STM32 HAL remains outside
the host build. Neither test suite validates the assembled board.

Next steps: verify datasheet voltage registers/conversions and implement cell/pack
voltage reads, then current, temperatures, charger measurements and protection
decoding. Add critical-data freshness/fault recovery and classification as those
drivers become available. Thresholds remain unconfigured. The existing MAX17320
address documentation discrepancy, CubeMX/generated I2C timing mismatch,
blocking UART sink, and exposed low-level write transport remain separate
foundation TODOs; this increment does not change device protocols or peripherals.

## Safety rules (always)

- `WriteConfig` APIs return `BMS_ERR_WRITE_DISABLED` and **never** touch the bus.
- Software `FAULT` is a **diagnostic state only** — it does not cut charge/discharge paths.
- Threshold helpers return `BMS_ERR_NOT_CONFIGURED` until limits are explicitly approved.
- Do **not** power, flash, or run the real PCB until a separate hardware review says so.
