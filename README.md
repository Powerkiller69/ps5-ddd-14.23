# PS5 DDD — Shutdown Diagnostic Payload

**Version:** 0.1.20  
**Platform:** PlayStation 5  
**Target firmware:** 13.60.0  
**Author:** unofficial_rd  
**Status:** Read-only diagnostic build

---

## Overview

PS5 DDD is a native PlayStation 5 payload designed to investigate the `turnOffBdDrive` function inside `SceShellCore` on firmware 13.60.0.

The project uses ps5debug-NG to communicate with the console, identify the target process, retrieve virtual memory mappings, and investigate executable memory regions.

**Important:** This release is a read-only diagnostic build. Memory patching is disabled. It does not modify `SceShellCore` or change Blu-ray drive behavior.

## Features

- Native PS5 ELF payload.
- Firmware identification and compatibility check.
- TCP communication with ps5debug-NG.
- Automatic `SceShellCore` process discovery.
- Process memory-map enumeration.
- Executable mapping inspection.
- Candidate address and RVA diagnostics.
- PS5 notification reporting.
- Debug logging with `unofficial_rd` attribution.
- No process-memory writes.

## Requirements

| Component | Requirement |
|---|---|
| Console | PlayStation 5 |
| Firmware | 13.60.0 |
| Debug service | ps5debug-NG |
| Debug port | TCP 744 |
| ELF loader | elfldr |
| ELF loader port | TCP 9021 |
| SDK | PS5 Payload SDK |
| Build environment | Ubuntu |

## Firmware Configuration

| Parameter | Value |
|---|---|
| Raw firmware identifier | `0x13600007` |
| Normalized firmware key | `0x13600000` |
| Target process | `SceShellCore` |
| Target PID observed | `58` |
| Function RVA under investigation | `0x3BC190` |
| Patch state | Disabled |

The PID may change between sessions. The payload discovers the process by name rather than relying on a permanently fixed PID.

## Project Structure

```text
ps5-ddd-v0.1.20-final/
│
├── Makefile
├── README.md
├── VERSION
├── RELEASE_STATUS.txt
├── build_ubuntu.sh
├── TRANSFER_AND_LOAD.md
│
├── config/
│   └── target.h
│
├── src/
│   └── main.c
│
└── docs/
    └── implementation-notes.md
```

## Build Instructions

### 1. Install or locate the PS5 Payload SDK

Expected SDK location:

```bash
/opt/ps5-payload-sdk
```

### 2. Configure the SDK environment

```bash
export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk
```

### 3. Compile

```bash
make clean
make
```

Alternatively:

```bash
chmod +x build_ubuntu.sh
./build_ubuntu.sh
```

### 4. Verify the output

```bash
ls -lh DDD_v0.1.20.elf
file DDD_v0.1.20.elf
readelf -h DDD_v0.1.20.elf
sha256sum DDD_v0.1.20.elf
```

## Deployment

Transfer the ELF to the Windows PC:

```powershell
scp root@100.114.191.99:/root/ps5-ddd-v0.1.20/DDD_v0.1.20.elf "C:\Users\Danish\Downloads\"
```

Verify ps5debug-NG connectivity:

```powershell
Test-NetConnection 192.168.2.55 -Port 744
```

Send the ELF to the loader:

```powershell
cd C:\Users\Danish\Downloads

cmd.exe /c "ncat.exe --send-only -v 192.168.2.55 9021 < DDD_v0.1.20.elf"
```

A successful TCP transfer does not, by itself, confirm that the payload completed its diagnostic checks.

## Diagnostic Workflow

The payload performs the following checks:

1. Starts the native PS5 payload.
2. Identifies the firmware version.
3. Connects to ps5debug-NG.
4. Finds `SceShellCore`.
5. Retrieves process memory-map information.
6. Identifies candidate mappings.
7. Inspects executable mapping information.
8. Reports whether the target mapping can be uniquely validated.
9. Sends a notification and exits.

## Logging

Example successful initialization:

```text
[DDD] v0.1.20 native PS5 payload starting
PATCH_ENABLED=0

[DDD] firmware raw=0x13600007
normalized=0x13600000
expected=0x13600000

[DDD][DEBUG-NG] connected to 192.168.2.55:744

[DDD][PROC] SceShellCore PID=58
```

Example mapping diagnostic:

```text
[DDD] map verification candidates=3
named_maps=3
executable_hits=0

[DDD] address-range check is not proof
that the RVA identifies turnOffBdDrive
no memory writes
```

## Troubleshooting

| Message | Meaning |
|---|---|
| Debug-NG connection failed | Check that ps5debug-NG is running and port 744 is reachable. |
| Firmware mismatch | The current firmware does not match the configured target. |
| SceShellCore not found | Process discovery did not identify the target process. |
| Mapping not uniquely validated | The executable mapping could not be established confidently. |
| No memory writes | Expected behavior in this release. |

### AutoMounter messages

Messages such as:

```text
this api is not available during DDD mount block
```

may appear in the surrounding console logs. They should be evaluated separately from the payload's own diagnostic output.

## Release Status

**v0.1.20 — Read-only diagnostic release**

Verified in the supplied runtime logs:

- Native payload launched.
- Firmware 13.60.0 detected.
- ps5debug-NG connection succeeded.
- `SceShellCore` discovered.
- Process memory maps retrieved.
- Target mapping validation remained unsuccessful.
- No memory writes performed.

The function's address and the executable image base must be validated independently before any future release can claim successful target identification.

## Credits

- **Project:** unofficial_rd
- **DDD research:** Gl0ttis / ps5-blu-point
- **Debug protocol research:** ItsJokerZz / ps5debug-NG
- **Capability research reference:** drakmor / ShadowMountPlus
- **Build environment:** PS5 Payload SDK

---

**By unofficial_rd**

*PS5 DDD — v0.1.20*
