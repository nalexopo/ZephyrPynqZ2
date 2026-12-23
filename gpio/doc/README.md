# PYNQ-Z2 EMIO GPIO with Zephyr

How to get the PYNQ-Z2 user LEDs, RGB LEDs, buttons and switches working from
Zephyr, end to end: Vivado hardware design, bitstream, devicetree, test app,
loading over JTAG.

Tested with Vivado/Vitis 2024.1, board in **JTAG boot mode** (JP1 = JTAG).

---

## 1. Why the PL is needed at all

On the PYNQ-Z2 none of the user I/O is wired to the PS MIO pins. LD0..LD3,
LD4/LD5 (RGB), BTN0..BTN3 and SW0/SW1 all go to **PL (FPGA) pins** in bank 35.

The PS GPIO controller can still drive them through **EMIO**: the PS7 exports
up to 64 extra GPIO lines into the fabric, and the bitstream routes them to
package pins. No AXI GPIO IP and no Zephyr PL driver is needed. The Zephyr
`xlnx,ps-gpio` driver is enough.

```
 Zephyr gpio API
      │
 PS GPIO controller (0xE000A000)
      │  bank 2 = EMIO[31:0]   (bank 3 = EMIO[63:32])
      │
 PS7 GPIO_0 port (16 bits) ──► PL fabric (IOBUFs) ──► package pins ──► LEDs/buttons
                                     ▲
                              needs the bitstream loaded
                              + PS↔PL level shifters enabled
```

EMIO numbering: `EMIO n` = Linux/Xilinx GPIO `54 + n` = **Zephyr `psgpio_bank2` pin n**.

### Pin map

| EMIO / bank2 pin | Signal   | Package pin | Dir |
|------------------|----------|-------------|-----|
| 0..3             | LD0..LD3 | R14, P14, N16, M14 | out |
| 4, 5, 6          | LD4 R, G, B | N15, G17, L15 | out |
| 7, 8, 9          | LD5 R, G, B | M15, L14, G14 | out |
| 10..13           | BTN0..BTN3 | D19, D20, L20, L19 | in (active high) |
| 14, 15           | SW0, SW1 | M20, M19 | in (active high) |

All are `LVCMOS33`.

---

## 2. Vivado: hardware design

Project: `/home/nalexopo/projects/VitisVivado/base/base.xpr`, block design
`design_1`.

### 2.1 Enable EMIO GPIO on the PS7

1. Open the block design and double-click **ZYNQ7 Processing System**.
2. **MIO Configuration → I/O Peripherals → GPIO**:
   - leave **GPIO MIO** enabled,
   - tick **EMIO GPIO (Width)** and set the width to **16**.
3. OK.

Resulting PS7 parameters (for reference):
```
PCW_GPIO_EMIO_GPIO_ENABLE = 1
PCW_GPIO_EMIO_GPIO_IO     = 16
```

The rest of the PS7 configuration (DDR, UART0, ENET0, QSPI, FCLK0 = 100 MHz,
M_AXI_GP0 clocked by FCLK0) is left as it was for the Ethernet work.

### 2.2 Make the GPIO port external

1. Right-click the `GPIO_0` interface pin on the PS7 → **Make External**.
2. Vivado names the port **`GPIO_0_0`**. Keep that name (the XDC below
   depends on it), or rename it and change the XDC to match.
3. **Validate Design** (F6).

The interface is a tri-state `gpio_rtl` bus (`_tri_i`, `_tri_o`, `_tri_t`).
The wrapper turns it into a single bidirectional port **`GPIO_0_0_tri_io[15:0]`**
with one IOBUF per bit, so the same pins work as input or output depending on
what Zephyr writes to the direction registers.

### 2.3 Regenerate the HDL (do not skip)

Editing the block design does **not** update the wrapper on its own.

1. In **Sources**, right-click `design_1.bd` → **Generate Output Products…** → Generate.
2. Right-click `design_1.bd` → **Create HDL Wrapper…** → *Let Vivado manage wrapper and auto-update*.
3. Check `base.gen/sources_1/bd/design_1/hdl/design_1_wrapper.v` now has
   `inout [15:0]GPIO_0_0_tri_io;`.



### 2.4 Constraints
Edit `base.srcs/constrs_1/new/base.xdc`:


### 2.5 Build and check

1. **Generate Bitstream** (runs synthesis and implementation as needed).
2. Check that it really worked:
   - `base.runs/synth_1/design_1_wrapper.vds` contains **no** `12-584` warnings:
     ```sh
     grep -c 12-584 base.runs/synth_1/design_1_wrapper.vds   # expect 0
     ```
   - `base.runs/impl_1/design_1_wrapper_io_placed.rpt` lists all 16
     `GPIO_0_0_tri_io[n]` on the expected pins as `BIDIR LVCMOS33 FIXED`.
3. Output: `base.runs/impl_1/design_1_wrapper.bit`.

### 2.6 Copy the bitstream into the Zephyr tree (every rebuild)

Vivado does **not** copy it for you, and the debug flow loads the copy:

```sh
cp base.runs/impl_1/design_1_wrapper.bit \
   ~/ZephyrWorkspace/Scratch/boards/tul/pynqz2/support/design_1_wrapper.bit
```

### 2.7 (Optional) Export XSA and rebuild the FSBL

**File → Export → Export Hardware…**, include bitstream → `base/gpio_wrapper.xsa`.
Point the Vitis platform (`platform_qspi`) at it and rebuild `zynq_fsbl`, then
copy `zynq_fsbl/build/fsbl.elf` to `boards/tul/pynqz2/support/fsbl.elf`.

For JTAG boot this is optional: adding EMIO GPIO barely changes `ps7_init`,
and in JTAG boot mode the FSBL does not program the PL anyway (that is done
separately, see 4.1). You need it for QSPI boot, where the FSBL loads the
bitstream from flash.

### 2.8 QSPI boot

`boards/tul/pynqz2/support/flash_pynqz2.sh` puts the bitstream into
`BOOT.bin` by default (FSBL, then `design_1_wrapper.bit`, then `zephyr.elf`).
The FSBL programs the PL and runs `ps7_post_config` before jumping to Zephyr,
so the manual register writes from 4.1 are not needed.

```sh
./boards/tul/pynqz2/support/flash_pynqz2.sh              # build + flash (JP1 = JTAG)
./boards/tul/pynqz2/support/flash_pynqz2.sh --no-flash   # only build build/boot/BOOT.bin
./boards/tul/pynqz2/support/flash_pynqz2.sh --no-bit     # leave the PL unprogrammed
PYNQZ2_BIT=/path/other.bit ./boards/tul/pynqz2/support/flash_pynqz2.sh
```

Bootgen prints `Partition ... range is overlapped` warnings for the `.bit`
partition. They are harmless: the bitstream goes to the PL through PCAP, not
to memory. After flashing, set JP1 to QSPI and power-cycle.

---

## 3. Zephyr

### 3.1 Devicetree (`boards/tul/pynqz2/pynqz2.dts`)

`zynq7000.dtsi` already describes the PS GPIO controller (`psgpio`,
`xlnx,ps-gpio`) with banks 0..3, but the **parent node is disabled**. Enable
both the parent and bank 2:

```dts
&psgpio { status = "okay"; };
&psgpio_bank2 { status = "okay"; };
```

Both are required:
- The `GPIO_XLNX_PS` driver Kconfig depends on `DT_HAS_XLNX_PS_GPIO_ENABLED`.
  With the parent disabled the driver is not built at all, and you get a link
  error (`__device_dts_ord_*` undefined).
- The parent driver maps the register block and hands the base address to
  each bank. Without it, bank init fails with "mapped base address missing".



### 3.2 The test app (`gpio/src/main.c`)

It configures the 10 LED channels as outputs and the 6 inputs, then:

1. **LED walk**: lights each LED channel in turn (LD0..LD3, then LD4 R/G/B, LD5 R/G/B).
2. **Colour cycle**: both RGB LEDs through red, green, yellow, blue, magenta, cyan, white.
3. **Interactive loop** (20 ms poll):
   - BTNn → LDn follows the button,
   - SW0 on → LD4 cycles colours, SW1 on → LD5 cycles colours,
   - every input change is printed: `BTN0..3=0100  SW0=1 SW1=0`.


## 4. Loading and running (JTAG boot)

The order is always: **reset → FSBL (ps7_init) → program the PL → PS↔PL
post-config → load Zephyr → run.**

### 4.1 What "program the PL" involves

In JTAG boot mode nothing programs the FPGA automatically, so the debug flow
does it after the FSBL has run `ps7_init`:

1. Load `design_1_wrapper.bit` into the PL.
2. Do what `ps7_post_config()` would normally do. Without this the EMIO
   signals never cross into the fabric:
   ```
   0xF8000008 = 0xDF0D   SLCR unlock
   0xF8000900 = 0xF      LVL_SHFTR_EN: enable all PS<->PL level shifters
   0xF8000240 = 0x0      FPGA_RST_CTRL: release FCLK resets
   0xF8000004 = 0x767B   SLCR lock
   ```

Both loaders below already do this.

### 4.2 Option A: VS Code + OpenOCD (debugging)

Launch config **"Debug Zephyr on PYNQ-Z2"** in `.vscode/launch.json`. It runs:

```
monitor pynqz2_prepare <support>/fsbl.elf <support>/design_1_wrapper.bit
load
set $pc = 0x00100000
```

`pynqz2_prepare` (in `boards/tul/pynqz2/support/openocd.cfg`) resets the
board, runs the FSBL for 3 s, halts it, then calls `pynqz2_load_bit`, which runs
`pld load 0 <bit>` (through `pld device virtex2 zynq_pl.bs 1`) and the
four register writes above.

Nothing else (xsct/hw_server, Vivado Hardware Manager) may hold the JTAG
cable at the same time.

### 4.3 Option B: xsct (run without a debugger)

```sh
xsct boards/tul/pynqz2/support/pynqz2.tcl
```

It does the same steps with `dow fsbl.elf`, `fpga -file <bit>` and `mwr`.
The bitstream is the first `*.bit` in `support/` (sorted by name), or set
`PYNQZ2_BIT=/path/to/file.bit`. It loads `build/zephyr/zephyr.bin` at
`0x00100000`.

### 4.4 Expected result

- The board's **DONE** LED turns on when the PL is programmed.
- Console (UART0, 115200):
  ```
  PYNQ-Z2 EMIO GPIO test (pynqz2)

  [1] LED walk
    LD0
    ...
  [2] RGB colour cycle (LD4 + LD5)
    red
    ...
  [3] Interactive: BTNn -> LDn, SW0 -> LD4 cycle, SW1 -> LD5 cycle
    BTN0..3=0000  SW0=0 SW1=0
  ```
- The LEDs follow the sequence, and pressing buttons or flipping switches
  prints a new line and changes the LEDs.

---


## 5. Other ways to add GPIO on the Zynq-7000

This project uses **PS GPIO over EMIO** (option B below). These are the
alternatives, what the hardware looks like for each, and when to pick which.

### 5.1 Overview

| | A. PS GPIO on MIO | B. PS GPIO on EMIO *(this project)* | C. AXI GPIO IP in the PL | D. Custom PL logic (PWM, etc.) |
|---|---|---|---|---|
| Where the pins are | Dedicated PS pins (MIO 0..53) | Any PL pin | Any PL pin | Any PL pin |
| Bitstream needed | No | Yes | Yes | Yes |
| Max lines | 54 (minus what DDR/QSPI/ENET/USB/SD/UART already use) | 64 (banks 2 and 3) | 32 per channel, 2 channels per IP, as many IPs as fit | whatever you build |
| AXI / address map in the PL | None | None | M_AXI_GP0 + interconnect + reset block | M_AXI_GP0 + your own registers |
| Zephyr driver | `xlnx,ps-gpio` (banks 0/1) | `xlnx,ps-gpio` (banks 2/3) | `xlnx,xps-gpio-1.00.a` (`gpio_xlnx_axi.c`) | e.g. `xlnx,xps-timer-1.00.a-pwm`, or write your own |
| Interrupts | PS GPIO IRQ (GIC SPI 20), works out of the box | same as MIO | Needs IP2INTC_Irpt wired to IRQ_F2P | Needs IRQ_F2P |
| PL resources | 0 | 1 IOBUF per pin | ~100–200 LUT/FF per IP, plus the interconnect | depends |
| Works before/without the PL | Yes | No | No | No |

### 6.2 A. PS GPIO on MIO pins

**Hardware:** nothing in the PL. In the PS7 configuration, under **MIO
Configuration**, set a free MIO pin to GPIO. Its electrical settings
(LVCMOS 1.8/2.5/3.3 V, pull-up, slew) come from the MIO bank voltage and the
PS7 settings, and are applied by `ps7_init` in the FSBL.

**Zephyr:** enable `&psgpio` and `&psgpio_bank0` (MIO 0..31) or
`&psgpio_bank1` (MIO 32..53), then use `<&psgpio_bank0 N flags>`. Optionally
add pinctrl, as done for UART0 in `pynqz2-pinctrl.dtsi`.

**Pros**
- Works without a bitstream: right after the FSBL, in QSPI boot before the PL
  is configured, or with no PL design at all.
- No Vivado rebuild needed just to add a pin. Only the FSBL/`ps7_init` has to
  set the MIO mux (or Zephyr pinctrl does it).
- Lowest latency (same APB registers as EMIO, without the PL in the path).

**Cons**
- Very few free pins. On the PYNQ-Z2 almost all MIO pins are used by DDR,
  QSPI, Ethernet, USB, SD and UART. The current PS7 config only leaves MIO 0,
  7, 10..13 and 48..51 as GPIO. Check the schematic for what they actually
  connect to before driving them.
- None of the PYNQ-Z2 user LEDs, buttons or switches are on MIO, so this
  option can't drive them.
- Fixed pin locations and bank voltages.

### 6.3 B. PS GPIO on EMIO (this project)

**Hardware:**
```
PS7.GPIO_0 (gpio_rtl, tri_i/tri_o/tri_t) ──► make external ──► GPIO_0_0_tri_io[n] ──► IOBUF ──► pin
```
The wrapper creates one IOBUF per bit. `tri_t` comes from the PS GPIO
output-enable register, so each pin is input or output under software control.

Variants of the same idea:
- **Split directions instead of tri-state:** don't make `GPIO_0` external as
  a whole. Connect only `GPIO_O[9:0]` to output ports (LEDs) and
  `GPIO_I[15:10]` to input ports (buttons/switches), using `xlslice` /
  `xlconcat`. No IOBUFs, and direction is fixed in hardware, so a software
  bug can't turn a button pin into an output. The cost is more block-design
  wiring, and changing direction needs a new bitstream.
- **EMIO into PL logic instead of pins:** EMIO bits can drive internal
  signals (resets, enables, mode selects of your own IP) or read status bits.
  It's a cheap control and status interface that needs no AXI.
- **Shared with other logic:** route EMIO through your own logic, e.g. an OR
  with a hardware heartbeat, or a mux between the CPU and a PL state machine.

**Pros**
- Same Zephyr driver as MIO. Just a different bank number in the devicetree.
- No AXI, no interconnect, no address assignment. The smallest possible PL
  design.
- Interrupts work like on MIO (one shared PS GPIO IRQ).
- Up to 64 lines, on any PL pin, at any PL bank voltage.

**Cons**
- Needs the bitstream loaded **and** `ps7_post_config` (level shifters on,
  FPGA resets released). Until then the pins are dead.
- Limited to 64 lines in total.
- Every pin change means a new bitstream (XDC edit, rebuild, copy to `support/`).
- Software access only (register writes over APB). No precise timing and no
  hardware PWM: fine for LEDs and buttons, too slow for bit-banging fast
  protocols.

### 6.4 C. AXI GPIO IP

**Hardware (block design):**
```
PS7.M_AXI_GP0 ──► AXI Interconnect / SmartConnect ──► axi_gpio_0.S_AXI
PS7.FCLK_CLK0 ──► all ACLKs
PS7.FCLK_RESET0_N ──► proc_sys_reset ──► interconnect/peripheral ARESETN
axi_gpio_0.GPIO  ──► make external ──► pins (XDC as in 2.4)
axi_gpio_0.GPIO2 ──► optional second channel (e.g. inputs)
axi_gpio_0.ip2intc_irpt ──► (xlconcat) ──► PS7.IRQ_F2P   (enable "Fabric Interrupts")
```
Steps: add the AXI GPIO IP and set its width, all-inputs/all-outputs and dual
channel options. Run **Connection Automation**, which adds the interconnect
and reset block. Assign an address in the **Address Editor** (usually
`0x4120_0000`). Enable `PCW_USE_FABRIC_INTERRUPT` / IRQ_F2P if you want
interrupts.

**Zephyr devicetree** (values must match the IP configuration and the
Address Editor):
```dts
/ {
	soc {
		axi_gpio0: gpio@41200000 {
			compatible = "xlnx,xps-gpio-1.00.a";
			reg = <0x41200000 0x10000>;
			gpio-controller;
			#gpio-cells = <2>;
			xlnx,gpio-width = <10>;
			xlnx,all-outputs = <1>;
			xlnx,all-inputs = <0>;
			xlnx,dout-default = <0>;
			xlnx,tri-default = <0>;
			xlnx,is-dual = <1>;
			/* IRQ_F2P[0] = GIC SPI 29 (ID 61). IRQ_F2P[8..15] = SPI 52..59 */
			interrupts = <GIC_SPI 29 IRQ_TYPE_LEVEL IRQ_DEFAULT_PRIORITY>;

			axi_gpio0_ch2: gpio2 {
				compatible = "xlnx,xps-gpio-1.00.a-gpio2";
				gpio-controller;
				#gpio-cells = <2>;
			};
		};
	};
};
```
Then use `<&axi_gpio0 N flags>` and `<&axi_gpio0_ch2 N flags>`.
See `boards/digilent/arty_a7/dts/arty_a7_arm_designstart.dtsi` in Zephyr for a
full example with the channel-2 properties (`xlnx,gpio2-width`,
`xlnx,all-inputs-2`, ...). No MMU work is needed: `soc/xlnx/zynq7000/common/soc.c`
maps every enabled `xlnx,xps-gpio-1.00.a` node as device memory using its
`reg`. Other custom AXI peripherals (option D) don't get this automatically,
so they need their own MMU region.

**Pros**
- Scales: add as many instances as you need, each independent with its own
  interrupt.
- Not tied to the PS GPIO block, so the same design and driver work on a
  MicroBlaze or another soft CPU.
- Per-channel defaults (output value, direction) are set in hardware and
  apply as soon as the PL is configured, before software runs.
- The standard Xilinx approach, matching the PYNQ base overlay and most
  tutorials.

**Cons**
- More hardware: AXI interconnect, reset block, a clock, an address map and
  timing closure, all for a few LEDs.
- More things to get wrong: the address in the devicetree must match the
  Address Editor, and interrupts need IRQ_F2P wiring plus the correct SPI
  number.
- Each access is an AXI transaction across the PS-PL boundary: slower than PS
  GPIO, and it stalls (bus hang) if the PL isn't programmed or its clock or
  reset isn't running.
- Needs the bitstream and `ps7_post_config`, like EMIO.

### 6.5 D. Custom PL logic

When plain on/off GPIO isn't enough:
- **PWM** (dim LEDs, mix RGB colours, servos): AXI Timer IP in PWM mode with
  Zephyr `xlnx,xps-timer-1.00.a-pwm` (`pwm_xlnx_axi_timer.c`), or your own
  PWM block controlled through EMIO bits or AXI registers.
- **Debouncing / edge detection in hardware** before the signal reaches EMIO
  or AXI GPIO.
- **Fast or precisely timed I/O** (WS2812 LEDs, custom serial protocols): a
  small state machine in the PL, with the CPU only writing data.

**Pros:** precise timing, offloads the CPU, any behaviour you want.
**Cons:** you write and verify HDL, and on the Zephyr side you need an
existing driver or your own.

### 6.6 Electrical notes for PL pins (B, C, D)

- PYNQ-Z2 user I/O (LEDs, buttons, switches, Pmod, Arduino headers) sits in
  PL banks at 3.3 V, so use `IOSTANDARD LVCMOS33`. The `IOSTANDARD` must
  match the bank's VCCO.
- Default drive is 12 mA with `SLOW` slew, which is plenty for LEDs. Add
  `DRIVE` / `SLEW` to the XDC only for faster signals.
- Inputs without a board resistor can float. Add `PULLDOWN true` or
  `PULLUP true` to the pin's XDC properties if the schematic doesn't show one.
- Pins without a `PACKAGE_PIN` constraint are placed at random and fail DRC
  (`UCIO-1` / `NSTD-1`). The `12-584` "No ports matched" warning means the
  XDC names a port that doesn't exist, which is just as bad (see section 5).

### 6.7 Which one to pick

- **A few LEDs, buttons or switches on PL pins, PS-only software:** EMIO (B).
  Least hardware, same driver as MIO.
- **Must work before or without a bitstream:** MIO (A), if a free pin exists.
- **More than 64 lines, many independent interrupt sources, hardware
  defaults at configuration time, or a design that must also run on
  MicroBlaze:** AXI GPIO (C).
- **Brightness, timing or protocol requirements:** custom logic or AXI Timer
  PWM (D).
