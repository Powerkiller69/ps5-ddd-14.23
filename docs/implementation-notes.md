# v0.1.20 implementation notes

- Wire framing: 12-byte little-endian header, magic `0xFFAABBCC`.
- Commands used: `CMD_PROC_LIST=0xBDAA0001`, `CMD_PROC_MAPS=0xBDAA0004`.
- Status words are bit-pair swapped on the wire; the client reverses that transform before comparing to `CMD_SUCCESS`.
- Map records are 58-byte packed records: name[32], start, end, offset, prot.
- No `CMD_PROC_WRITE` or other write-capable opcode is issued.
- Network endpoint is currently compiled from `config/target.h`.
