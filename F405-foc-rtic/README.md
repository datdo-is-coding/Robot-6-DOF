# F405-foc-rtic

Hybrid **Rust (`RTIC 2.4` + `embassy-stm32 0.6` + `embassy-usb 0.6`) + C** firmware for the `foc_v2` STM32F405RGT6 board, keeping [`../F405-foc/`](../F405-foc/) intact as a fallback.

## Architecture

| Layer | Implementation | Rate / Trigger |
|---|---|---|
| Hardware Protection | `DRV8323RS` OCP/VDS/UVLO, `TIM1` deadtime `202 ns` (`DTG=34`), `PB11` `EXTI11` instant Hi-Z (`prio 15`) | Hardware / async |
| FOC Current Loop | RTIC `ADC` ISR (`prio 12`), pure Rust `foc_core` + pipelined `SPI3` MA730 + KCL + smooth deadtime comp | `20 kHz` |
| Velocity Loop | RTIC software task (`prio 8`), single-PLL + LUT-Jacobian `ctrl_rpm` | `1 kHz` |
| Position / Impedance Loop | RTIC software task (`prio 7`), C S-curve (`foc_c_traj_step_500hz`) + Rust PID/impedance | `500 Hz` |
| CAN / USB CDC | `embassy-stm32` `CAN1` (`500 kbps`) + `embassy-usb` CDC-ACM (`0xA5A5` binary protocol, `prio 4`) | Event-driven |
| Telemetry | RTIC async task (`prio 3`, `TIM2` monotonic), updates `dbg` (`96 B`) + up to 10 plotter channels | `100 Hz` |
| Diagnostics | RTIC async task (`prio 2`), `DRV8323RS` auto-init/fault latch, LEDs, `self_commissioning` finalize, Flash Sector 11 save, `dbg.cmd` sync | `10 Hz` |

> **Hardware note (`foc_v2`)**: There is no physical `USART` connector on `foc_v2`; `CAN1` (`PB8/PB9`, `500 kbps`) and `USB OTG FS CDC` (`PA11/PA12`, virtual COM port) fulfill the `CAN / UART` event-driven layer. Flash Sector 11 (`0x080E0000`, `128 KB`) is reserved and shared verbatim with `F405-foc` (`sizeof(memory_t) = 4292`, `SOF=0xAA`, `EOF=0x55`).

## Hybrid C Reuse

`build.rs` compiles pure C modules from `../F405-foc/App_User/` (`FOC_math.c`, `lpf.c`, `pll_filter.c`, `pll.c`, `pid_utils.c`, `motor.c`, `impedance_control.c`, `trajectory.c`, `sliding_mode_observer.c`, `hfi_sdft.c`, `hfi_lpf.c`, `FOC_utils.c`, `self_commissioning.c`, `storage.c`) together with `c_bridge/foc_c_bridge.c` into `libfoc_legacy_c.a`. Rust handles startup, clocks, interrupts, RTIC scheduling, USB/CAN, FOC fast loop, and Flash writes (`libm`-backed math shims avoid Newlib bloat).

## Build, Test & Inspect

```bash
# Host unit tests (foc_core + protocol)
cargo test --lib --target x86_64-unknown-linux-gnu

# Firmware build (STM32F405RGT6, Flash capped at 896 KB)
cargo build
cargo build --release

# Size and 96-byte dbg struct check
arm-none-eabi-size target/thumbv7em-none-eabihf/release/f405-foc-rtic
arm-none-eabi-gdb -batch -ex "p sizeof(dbg)" -ex "ptype /o dbg" target/thumbv7em-none-eabihf/release/f405-foc-rtic
```

Flash with `probe-rs` when an ST-Link is connected:

```bash
probe-rs run --chip STM32F405RGTx target/thumbv7em-none-eabihf/release/f405-foc-rtic
```
