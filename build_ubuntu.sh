#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "$0")" && pwd)"
SDK="${PS5_PAYLOAD_SDK:-/opt/ps5-payload-sdk}"
CC="$SDK/bin/prospero-clang"

if [[ ! -x "$CC" ]]; then
  echo "ERROR: Prospero compiler not found or not executable: $CC" >&2
  echo "Set PS5_PAYLOAD_SDK to your installed PS5 Payload SDK path." >&2
  exit 2
fi

cd "$ROOT"
echo "[DDD] Building native PS5 payload v0.1.20"
echo "[DDD] SDK: $SDK"
make clean PS5_PAYLOAD_SDK="$SDK"
make PS5_PAYLOAD_SDK="$SDK"

if [[ ! -s DDD_v0.1.20.elf ]]; then
  echo "ERROR: ELF output missing or empty." >&2
  exit 3
fi

file DDD_v0.1.20.elf
readelf -h DDD_v0.1.20.elf
sha256sum DDD_v0.1.20.elf
echo "[DDD] Build command completed. Console runtime validation is still required."
