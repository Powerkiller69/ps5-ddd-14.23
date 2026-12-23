# v0.1.20 build and transfer commands

This is a **read-only diagnostic payload source package**. It does not contain a SceShellCore process-memory writer or a shutdown/Blu-ray bypass patch. No patch-write shell command is provided.

## Windows PowerShell — upload source to Ubuntu

Run from the directory containing this ZIP:

```powershell
scp .\ps5-ddd-v0.1.20-final-source.zip root@100.114.191.99:/root/
ssh root@100.114.191.99
```

## Ubuntu — extract and build

```bash
cd /root
unzip -o ps5-ddd-v0.1.20-final-source.zip
cd ps5-ddd-v0.1.20-final
export PS5_PAYLOAD_SDK=/opt/ps5-payload-sdk
./build_ubuntu.sh
```

The output should be `DDD_v0.1.20.elf`. A successful compile does not establish that the payload works on-console; verify the ELF header and then test its read-only diagnostic behavior.

## Windows PowerShell — copy ELF back

Open a second PowerShell window in the desired destination folder:

```powershell
scp root@100.114.191.99:/root/ps5-ddd-v0.1.20-final/DDD_v0.1.20.elf .
```

## Windows PowerShell — send ELF to the PS5 loader

With the PS5 ELF loader listening on TCP port 9021:

```powershell
cmd.exe /c "ncat.exe --send-only -v 192.168.2.55 9021 < DDD_v0.1.20.elf"
```

If `ncat.exe` is not on PATH, use its full path, for example:

```powershell
cmd.exe /c "\"C:\Program Files (x86)\Nmap\ncat.exe\" --send-only -v 192.168.2.55 9021 < DDD_v0.1.20.elf"
```

A successful TCP send only confirms the bytes were sent to the loader; it does not prove execution succeeded.

## Diagnostic behavior

- Firmware check: PS5 13.60 (`0x13600000` normalized key).
- Debugger: ps5debug-NG at `192.168.2.55:744`.
- Process discovery: `SceShellCore` by process name.
- Map query: ps5debug-NG process maps.
- Diagnostic RVA: `0x3BC190`.
- Patch mode: disabled; no process write operation is implemented.

The v0.1.20 map validator currently uses named `SceShellCore.elf` records. The user's later map dump shows a separate `executable` mapping with `prot=5`; that discrepancy remains unresolved in this source release. Do not interpret a map-range match as proof of function identity or patch readiness.
