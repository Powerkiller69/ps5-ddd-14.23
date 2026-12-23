# PS5 DDD - turnOffBdDrive Patch


**important note:**
**currently only enables the disc drive**
**use this as a base code to keep the drive from shutting down**

**movie and games support are WIP**


**Version:** 0.1.20
**Platform:** PlayStation 5
**Target firmware:** 13.60.0
**Author:** unofficial_rd

Native PS5 payload that patches `SceShellCore::turnOffBdDrive` on firmware 13.60.0
so the Blu-ray drive stays powered when OK is pressed on the DDD pairing dialog.

Verified working on 13.60.0 with `kstuff.elf` loaded (nexHEN autoload), ps5debug-NG
on TCP 744, and elfldr on TCP 9021.

---

## Target

| Parameter | Value |
|---|---|
| Firmware | 13.60.0 |
| Raw firmware id | `0x13600007` |
| Normalized firmware key | `0x13600000` |
| Target process | `SceShellCore` |
| Target function | `turnOffBdDrive` |
| Target RVA | `0x3BC190` |
| Patch bytes | `0x90C3C031` = `31 C0 C3 90` (`xor eax,eax; ret; nop`) |

The patch writes 4 bytes to `base + 0x3BC190`. `C3` (`ret`) returns before the
trailing `90` byte executes, so the write is safe even if `turnOffBdDrive` had
more instructions after the `xor`.

---

## Requirements

| Component | Requirement |
|---|---|
| Console | PlayStation 5 |
| Firmware | 13.60.0 |
| Debug service | ps5debug-NG (TCP 744) |
| XOM bypass | kstuff loaded — **mandatory** |
| ELF loader | elfldr (TCP 9021) |
| SDK | PS5 Payload SDK |
| Build environment | Ubuntu |

**Do not run without kstuff.** The write targets an executable page. Without the
XOM/XOTEXT bypass, the write faults and the console crashes. The payload gates
on kstuff and aborts cleanly (exit 15) if it isn't detected.

The tested workflow is nexHEN autoload: enable kstuff in nexHEN's autoload list,
let the full chain come up (`kstuff`, `elfldr`, `ps5debug-NG`, ...), then send
this ELF to port 9021.

---

## Build

Requires the [ps5-payload-sdk](https://github.com/ps5-payload-dev/sdk) at
`/opt/ps5-payload-sdk` (or set `PS5_PAYLOAD_SDK` to your install path).

```sh
export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk
make clean
make
```

Or use the wrapper which also prints `readelf -h` and a SHA256:

```sh
./build_ubuntu.sh
```

Output: `DDD_v0.1.20.elf`.

Verify the built ELF contains the current logic:

```sh
strings DDD_v0.1.20.elf | grep -E 'PROT_EXEC candidates|kstuff process:|base from exec map'
```

Expected — all three lines present.

---

## Deploy

1. Reboot the PS5 and let the full chain come up:
   - Relapse (OpenWrt exploit service)
   - nexHEN autoloads `kstuff`, `elfldr`, `ps5debug-NG`, ...
   - DDD pairing dialog appears
2. From Windows PowerShell, confirm ps5debug-NG is listening:
   ```powershell
   Test-NetConnection 192.168.2.55 -Port 744
   ```
   Expected: `TcpTestSucceeded : True`
3. Confirm `kstuff.elf` is in ps5debug-NG's process list.
4. Send the ELF to elfldr on port 9021:
   ```powershell
   cmd /c 'ncat 192.168.2.55 9021 < "C:\Users\Danish\Downloads\DDD_v0.1.20.elf"'
   ```
5. Watch the klog on the OpenWrt router:
   ```sh
   ssh root@192.168.2.1
   logread -f | grep -i DDD
   ```
6. Press **OK** on the DDD pairing dialog.
7. Confirm the BD drive stays powered:
   ```sh
   logread -f | grep -i ahcich1
   ```
   No `ahcich1: BD_drive Suspend` line means the patch worked.

---

## Runtime verification

Expected klog from a working run on 13.60.0 (base address varies with ASLR):

```text
[DDD] v0.1.20 native PS5 payload starting; PATCH_ENABLED=1
[DDD] firmware raw=0x13600007 normalized=0x13600000 expected=0x13600000
[DDD][DEBUG-NG] connected to 192.168.2.55:744
[DDD][PROC] SceShellCore PID=58
[DDD] kstuff process: kstuff.elf (pid=81)
[DDD][KCAPS] probing 64 PROT_EXEC candidates (fw=13.60)
[DDD] signature probe: no match
[DDD] using first PROT_EXEC map below 4GB as base
[DDD] base from exec map: 0xf038000 (start=0xf038000 offset=0x0 prot=0x5)
[DDD] base=0xf038000
[DDD] target=0xf3f4190
[DDD][VERIFY] target=0xf3f4190 in exec map [0xf038000, 0x1099c000) prot=0x5
[DDD] writing 0x90c3c031 to 0xf3f4190 (pid=58)
[DDD] patch written successfully
[DDD] notify rc=0: DDD: turnOffBdDrive patched. BD drive should stay powered.
# process pid=96, payload.elf calls exit() exit_value=0.
```

Key lines:

| Line | Meaning |
|---|---|
| `kstuff process: kstuff.elf (pid=...)` | kstuff is loaded |
| `probing N PROT_EXEC candidates` | Only executable maps below 4 GB considered |
| `signature probe: no match` | Expected on kstuff-ng (nexHEN) |
| `using first PROT_EXEC map below 4GB as base` | Fallback path used |
| `base from exec map: 0x... prot=0x5` | `prot=0x5` = `PROT_READ\|PROT_EXEC` |
| `patch written successfully` | ps5debug-NG verified the write |
| `exit_value=0` | Payload finished cleanly |

---

## Design

**Wire protocol** — matches ps5debug-NG v1.3.x:

- 12-byte little-endian header: `{ u32 magic=0xFFAABBCC, u32 cmd, u32 datalen }`
- Status words are bit-pair swapped (`bitswap32`) before comparing to `CMD_SUCCESS = 0x40000000`
- Commands used:
  - `CMD_PROC_LIST  = 0xBDAA0001`
  - `CMD_PROC_READ  = 0xBDAA0002`
  - `CMD_PROC_WRITE = 0xBDAA0003`
  - `CMD_PROC_MAPS  = 0xBDAA0004`

**Records:**

- Process record: `char name[32]; int32_t pid;` (36 bytes packed)
- Map record: `char name[32]; uint64_t start, end, offset; uint16_t prot;` (58 bytes packed)
- `CMD_PROC_READ` / `CMD_PROC_WRITE` body: `{ u32 pid; u64 address; u32 length; }` (16 bytes packed)

**kstuff detection:**

1. Primary — `CMD_PROC_LIST`: a process with `kstuff` in its name means kstuff is loaded. Works on kstuff-ng (nexHEN autoload).
2. Secondary — kstuff-lite ShellCore patch signature probe (per-firmware offsets, whole-signature `memcmp`, `PROT_EXEC` maps only). Definitive on kstuff-lite builds that apply both patches.

**Base selection:**

- Signature probe matched → use the matched base
- Otherwise → first `PROT_EXEC` mapping below 4 GB (`start - offset` if offset nonzero, else `start`)

**Target write:**

- `target = base + 0x3BC190`
- Verify `target` falls in an executable mapping before writing
- Write `0x90C3C031` as 4 bytes, verified by ps5debug-NG readback

---

## Exit codes

| Code | Meaning |
|---|---|
| `0` | success — patch written |
| `10` | firmware mismatch |
| `11` | ps5debug-NG not reachable on 744 |
| `12` | SceShellCore not found in process list |
| `13` | `CMD_PROC_MAPS` failed |
| `15` | kstuff not detected (would crash on XOM) |
| `16` | target address not inside any executable map |
| `17` | `CMD_PROC_WRITE` failed |

---

## Known limitations

- **Firmware-specific.** RVA `0x3BC190` is `turnOffBdDrive` for 13.60.0 only. Other firmware needs re-derivation in IDA, plus a new row in `g_cap_rows` in `src/main.c` for the capability probe.
- **ps5debug-NG required.** No embedded kernel primitive.
- **kstuff required.** XOM/XOTEXT bypass. Do not run without it.
- **Base fallback is a heuristic.** "First `PROT_EXEC` map below 4 GB" was SceShellCore's `.text` on the tested setup. The `[DDD][VERIFY]` line confirms the target lands in an exec map but does not prove it is `turnOffBdDrive`. If a future firmware maps SceShellCore higher or has another exec map first, this could pick the wrong base.

---

## Project structure

```text
ps5-ddd-v0.1.20-final/
├── Makefile
├── README.md
├── VERSION
├── build_ubuntu.sh
├── config/
│   └── target.h
├── src/
│   └── main.c
└── docs/
    └── implementation-notes.md
```

---

## Credits

- DDD bypass idea and 13.60 RVA: [Gl0ttis/ps5-blu-point](https://github.com/Gl0ttis/ps5-blu-point)
- kstuff capability probe concept: [drakmor/shadowMountPlus](https://github.com/drakmor/shadowMountPlus)
- ps5debug-NG protocol: [ItsJokerZz/ps5debug-NG](https://github.com/ItsJokerZz/ps5debug-NG)
- Build environment: PS5 Payload SDK

---

**PS5 DDD - turnOffBdDrive Patch**
**Version 0.1.20**
**By unofficial_rd**
