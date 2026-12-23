# PS5 DDD v0.1.20 — native read-only verifier

**By unofficial_rd**

This is a native PS5 `.elf` payload source release. It requires ps5debug-NG v1.3.x to be running on the console at `192.168.2.55:744`.

## What it does

- Checks that the console firmware normalizes to `0x13600000` (13.60).
- Connects to ps5debug-NG over TCP port 744.
- Uses `CMD_PROC_LIST` to identify `SceShellCore` by process name (no PID scan).
- Uses `CMD_PROC_MAPS` to retrieve the target's VM mappings.
- Derives candidate image bases from named `SceShellCore.elf` map records and their file offsets.
- Checks whether `candidate_base + 0x3BC190` falls inside exactly one executable mapping.
- Sends PS5 notifications for missing ps5debug-NG, unsupported firmware, missing process, and validation status.

## Safety / scope

`DDD_PATCH_ENABLED` is fixed at `0`. This release has no process-write command, no patch writer, and does not alter SceShellCore. The executable-map check is only a range check; it does **not** prove that RVA `0x3BC190` is `turnOffBdDrive`. A definitive function identity requires matching the exact firmware binary's symbols/disassembly.

## Build on Ubuntu with the Prospero Payload SDK

```sh
cd /path/to/ps5-ddd-v0.1.20
export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk
make clean
make
file DDD_v0.1.20.elf
```

Expected output name: `DDD_v0.1.20.elf`.

## Console setup

1. Start ps5debug-NG on the PS5 and confirm its TCP server is listening on port 744.
2. Confirm the PS5 is reachable at `192.168.2.55` from the payload's network context.
3. Load `DDD_v0.1.20.elf` with your normal ELF loader.

If ps5debug-NG is not running, the payload notification says to start it and rerun the ELF.

## Verification status

This archive contains native C source and SDK Makefile only. The Prospero SDK is not present in this build environment, so the `.elf` has **not** been compiled or runtime-tested here. Do not treat this source ZIP as a compiled ELF release.
