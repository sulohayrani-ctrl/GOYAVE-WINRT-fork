<!-- coderabbit-ai-generated:v1 -->

# SC8830 Windows timer port: event hardware prototype

This directory contains an **incomplete, experimental hardware backend** for the SM-T116 SC8830 AP timer. It is not a Windows HAL extension or a flashable image. It is not wired into the firmware or Windows.

The target reported by the tablet owner is Windows RT 8.1 ARM32 WinPE version 6.3.9600.16384, WIM boot index 2. The existing UEFI driver uses AP timer bank 0 channel 1 at 32,768 Hz. This backend implements bounded busy polling, one-shot and periodic programming, interrupt acknowledgment and stop using that driver's register order. It validates tick ranges before changing hardware. The caller must map the correct channel, supply ordered 32-bit MMIO reads and writes, initialize `armed` to zero, and serialize all operations.

The event source alone does not provide a Windows clock. Work still required includes a suitable free-running counter, clock and interrupt mux setup, HAL timer registration against the exact Windows HAL interface, CSRT and DSDT entries matching the extension's identity, and a driver package accepted by the Windows image. Verify the real interrupt and counter on hardware before trusting them. Do not advertise a GTDT for the observed stationary ARM generic counter.

The reference [NtHalExts timer example](https://github.com/Wack0/NtHalExts/tree/17cb702a456e464cec55fc0ee2aa9ca53e425d8b/halextgit) demonstrates Windows registration, but uses ARM generic timer registers. Its Win8 M2-era headers do not prove the interface for the target 9600 HAL.

Host test from the repository root:

```sh
gcc-14 -std=c11 -Wall -Wextra -Werror -pedantic -fsanitize=undefined,address -g tools/test-sc8830-hal-event.c WindowsHal/Sc8830Timer/EventTimer.c -o /tmp/test-sc8830-hal-event
/tmp/test-sc8830-hal-event
```
