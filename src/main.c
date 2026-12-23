/*
 * PS5 DDD v0.1.20 — native PS5 payload with patch writer.
 *
 * kstuff detection:
 *   1. Process list (primary) — kstuff.elf visible via CMD_PROC_LIST.
 *      This is definitive on kstuff-ng (nexHEN) which does NOT apply
 *      kstuff-lite's ShellCore patches.
 *   2. Signature probe (bonus confidence) — reads SceShellCore text at
 *      kstuff-lite's per-firmware offsets and matches the patch bytes.
 *      Only runs on PROT_EXEC maps so candidate count stays small.
 *
 * Base resolution: signature match base if probe succeeds, else first
 * PROT_EXEC map below 4GB (which is what the earlier Python run found
 * at 0x6c94c000 and which successfully patched turnOffBdDrive).
 */
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <ps5/kernel.h>
#include <ps5/klog.h>
#include "target.h"

#define PACKET_MAGIC       0xFFAABBCCu
#define CMD_PROC_LIST      0xBDAA0001u
#define CMD_PROC_READ      0xBDAA0002u
#define CMD_PROC_WRITE     0xBDAA0003u
#define CMD_PROC_MAPS      0xBDAA0004u
#define CMD_SUCCESS        0x40000000u

#define MAX_PROCESSES      4096u
#define MAX_MAPS           8192u
#define PROCESS_NAME_SIZE  32u
#define MAP_NAME_SIZE      32u
#define MAP_RECORD_SIZE    58u
#define PROT_EXEC          0x0004u

/* kstuff-lite ShellCore patch table (per firmware) */
#define CAP_SIG_MAX 6u
#define SM_KSTUFF_CAP_SYSDIRPATH (1u << 0)
#define SM_KSTUFF_CAP_TROPHY     (1u << 1)

typedef struct {
    uint16_t firmware;
    const char *name;
    uint32_t sysdir_off;
    uint8_t  sysdir_len;
    uint8_t  sysdir_sig[CAP_SIG_MAX];
    uint32_t trophy_off;
    uint8_t  trophy_len;
    uint8_t  trophy_sig[CAP_SIG_MAX];
} shellcore_cap_row_t;

static const shellcore_cap_row_t g_cap_rows[] = {
    {
        .firmware   = 0x1360,
        .name       = "13.60",
        .sysdir_off = 0x69C6CAu,
        .sysdir_len = 2,
        .sysdir_sig = { 0x66, 0x90 },
        .trophy_off = 0xBE214Au,
        .trophy_len = 1,
        .trophy_sig = { 0xEB },
    },
};

#define MAX_CANDIDATES 64u

extern int sceKernelSendNotificationRequest(int, void *, size_t, int);
typedef struct { char reserved[45]; char message[3075]; } notify_request_t;

#pragma pack(push, 1)
typedef struct { uint32_t magic, command, data_length; } packet_header_t;
typedef struct { char name[PROCESS_NAME_SIZE]; int32_t pid; } process_record_t;
typedef struct {
    char name[MAP_NAME_SIZE];
    uint64_t start, end, offset;
    uint16_t prot;
} map_record_t;
typedef struct {
    uint32_t pid;
    uint64_t address;
    uint32_t length;
} proc_mem_body_t;
#pragma pack(pop)

static void notify_user(const char *s) {
    notify_request_t n; memset(&n, 0, sizeof(n));
    snprintf(n.message, sizeof(n.message), "%s", s);
    int rc = sceKernelSendNotificationRequest(0, &n, sizeof(n), 0);
    klog_printf("[DDD] notify rc=%d: %s\n", rc, s);
}

static int send_all(int fd, const void *buf, size_t len) {
    const uint8_t *p = (const uint8_t *)buf;
    while (len) { ssize_t n = send(fd, p, len, 0); if (n <= 0) return -1; p += n; len -= (size_t)n; }
    return 0;
}

static int recv_all(int fd, void *buf, size_t len) {
    uint8_t *p = (uint8_t *)buf;
    while (len) { ssize_t n = recv(fd, p, len, MSG_WAITALL); if (n <= 0) return -1; p += n; len -= (size_t)n; }
    return 0;
}

static uint32_t bitswap32(uint32_t x) {
    return ((x >> 1) & 0x55555555u) | ((x << 1) & 0xAAAAAAAAu);
}

static int send_command(int fd, uint32_t cmd, const void *body, uint32_t body_len) {
    packet_header_t h = { PACKET_MAGIC, cmd, body_len };
    if (send_all(fd, &h, sizeof(h)) != 0) return -1;
    if (body_len && send_all(fd, body, body_len) != 0) return -1;
    uint32_t status = 0;
    if (recv_all(fd, &status, sizeof(status)) != 0) return -1;
    if (bitswap32(status) != CMD_SUCCESS) {
        klog_printf("[DDD][DEBUG-NG] command 0x%08x failed wire_status=0x%08x\n", cmd, status);
        return -2;
    }
    return 0;
}

static int proc_read(int fd, int32_t pid, uint64_t address, void *buf, uint32_t len)
{
    packet_header_t h = { PACKET_MAGIC, CMD_PROC_READ,
                          (uint32_t)sizeof(proc_mem_body_t) };
    proc_mem_body_t body = { (uint32_t)pid, address, len };

    if (send_all(fd, &h, sizeof(h)) != 0) return -1;
    if (send_all(fd, &body, sizeof(body)) != 0) return -2;

    uint32_t status = 0;
    if (recv_all(fd, &status, 4) != 0) return -3;
    if (bitswap32(status) != CMD_SUCCESS) return -4;

    if (recv_all(fd, buf, len) != 0) return -5;
    return 0;
}

static int write_process_memory(int fd, int32_t pid, uint64_t address,
                                const void *data, uint32_t len)
{
    packet_header_t h = { PACKET_MAGIC, CMD_PROC_WRITE,
                          (uint32_t)sizeof(proc_mem_body_t) };
    proc_mem_body_t body = { (uint32_t)pid, address, len };

    if (send_all(fd, &h, sizeof(h)) != 0) return -1;
    if (send_all(fd, &body, sizeof(body)) != 0) return -2;

    uint32_t status = 0;
    if (recv_all(fd, &status, 4) != 0) return -3;
    if (bitswap32(status) != CMD_SUCCESS) {
        klog_printf("[DDD] PROC_WRITE phase 1 ack failed: wire=0x%08x\n", status);
        return -4;
    }

    if (send_all(fd, data, len) != 0) return -5;

    if (recv_all(fd, &status, 4) != 0) return -6;
    if (bitswap32(status) != CMD_SUCCESS) {
        klog_printf("[DDD] PROC_WRITE phase 2 verify failed: wire=0x%08x\n", status);
        return -7;
    }
    return 0;
}

static int connect_debugger(void) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) return -1;
    struct timeval tv = { 5, 0 };
    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
    struct sockaddr_in sa; memset(&sa, 0, sizeof(sa));
    sa.sin_len = sizeof(sa); sa.sin_family = AF_INET;
    sa.sin_port = htons(DDD_DEBUG_PORT);
    if (inet_pton(AF_INET, DDD_DEBUG_HOST, &sa.sin_addr) != 1 ||
        connect(fd, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
        klog_printf("[DDD][DEBUG-NG] connect %s:%d failed errno=%d\n",
                    DDD_DEBUG_HOST, DDD_DEBUG_PORT, errno);
        close(fd); return -1;
    }
    klog_printf("[DDD][DEBUG-NG] connected to %s:%d\n",
                DDD_DEBUG_HOST, DDD_DEBUG_PORT);
    return fd;
}

static int get_process_list(int fd, process_record_t **out, uint32_t *count) {
    uint32_t n = 0;
    if (send_command(fd, CMD_PROC_LIST, NULL, 0) != 0 ||
        recv_all(fd, &n, 4) != 0) return -1;
    if (!n || n > MAX_PROCESSES) {
        klog_printf("[DDD] invalid process count=%u\n", n); return -2;
    }
    process_record_t *p = calloc(n, sizeof(*p));
    if (!p) return -3;
    if (recv_all(fd, p, (size_t)n * sizeof(*p)) != 0) { free(p); return -4; }
    *out = p; *count = n; return 0;
}

static int find_shellcore_pid(int fd, int32_t *pid_out) {
    process_record_t *p = NULL; uint32_t n = 0; int found = 0;
    if (get_process_list(fd, &p, &n) != 0) return -1;
    for (uint32_t i = 0; i < n; i++) {
        p[i].name[PROCESS_NAME_SIZE - 1] = '\0';
        if (strcmp(p[i].name, "SceShellCore") == 0) {
            *pid_out = p[i].pid; found++;
            klog_printf("[DDD][PROC] SceShellCore PID=%d\n", p[i].pid);
        }
    }
    free(p);
    return found == 1 ? 0 : -2;
}

static int get_maps(int fd, int32_t pid, map_record_t **out, uint32_t *count) {
    uint32_t upid = (uint32_t)pid, n = 0;
    if (send_command(fd, CMD_PROC_MAPS, &upid, sizeof(upid)) != 0 ||
        recv_all(fd, &n, 4) != 0) return -1;
    if (!n || n > MAX_MAPS) {
        klog_printf("[DDD] invalid map count=%u\n", n); return -2;
    }
    map_record_t *m = calloc(n, sizeof(*m));
    if (!m) return -3;
    if (recv_all(fd, m, (size_t)n * MAP_RECORD_SIZE) != 0) { free(m); return -4; }
    *out = m; *count = n; return 0;
}

static int addr_in_any_map(const map_record_t *maps, uint32_t n, uint64_t addr)
{
    for (uint32_t i = 0; i < n; i++) {
        if (maps[i].start <= addr && addr < maps[i].end)
            return 1;
    }
    return 0;
}

static const shellcore_cap_row_t *find_cap_row(void)
{
    uint16_t fw = (uint16_t)((kernel_get_fw_version() >> 16) & 0xffffu);
    for (size_t i = 0; i < sizeof(g_cap_rows) / sizeof(g_cap_rows[0]); i++) {
        if (g_cap_rows[i].firmware == fw)
            return &g_cap_rows[i];
    }
    return NULL;
}

/* Signature probe. Candidates are PROT_EXEC maps below 4GB only —
 * that's where the CPU actually executes. The high-address named
 * SceShellCore.elf maps with prot=0 are kernel-internal views, not
 * the CPU-visible code, so we skip them. */
static int probe_kstuff_caps(int fd, int32_t pid,
                             const map_record_t *maps, uint32_t map_count,
                             uint64_t *base_out, uint32_t *caps_out)
{
    const shellcore_cap_row_t *row = find_cap_row();
    if (!row) {
        return -1;
    }

    uint64_t cands[MAX_CANDIDATES];
    size_t nc = 0;

    for (uint32_t i = 0; i < map_count && nc < MAX_CANDIDATES; i++) {
        if (maps[i].start >= maps[i].end) continue;
        if (maps[i].start < maps[i].offset) continue;
        if (maps[i].start >= 0x100000000ULL) continue;
        if (!(maps[i].prot & PROT_EXEC)) continue;  /* exec maps only */

        uint64_t c = (maps[i].offset == 0)
                     ? maps[i].start
                     : maps[i].start - maps[i].offset;
        if (c == 0) continue;

        int dup = 0;
        for (size_t j = 0; j < nc; j++)
            if (cands[j] == c) { dup = 1; break; }
        if (!dup) cands[nc++] = c;
    }

    klog_printf("[DDD][KCAPS] probing %lu PROT_EXEC candidates (fw=%s)\n",
                (unsigned long)nc, row->name);

    uint64_t partial_base = 0;
    uint32_t partial_caps = 0;

    for (size_t c = 0; c < nc; c++) {
        uint64_t base = cands[c];
        uint32_t caps = 0;

        uint64_t sys_addr = base + row->sysdir_off;
        if (addr_in_any_map(maps, map_count, sys_addr)) {
            uint8_t buf[CAP_SIG_MAX] = {0};
            if (proc_read(fd, pid, sys_addr, buf, row->sysdir_len) == 0 &&
                memcmp(buf, row->sysdir_sig, row->sysdir_len) == 0) {
                caps |= SM_KSTUFF_CAP_SYSDIRPATH;
            }
        }

        uint64_t tro_addr = base + row->trophy_off;
        if (addr_in_any_map(maps, map_count, tro_addr)) {
            uint8_t buf[CAP_SIG_MAX] = {0};
            if (proc_read(fd, pid, tro_addr, buf, row->trophy_len) == 0 &&
                memcmp(buf, row->trophy_sig, row->trophy_len) == 0) {
                caps |= SM_KSTUFF_CAP_TROPHY;
            }
        }

        if (caps) {
            klog_printf("[DDD][KCAPS] base=0x%llx sysdirpath=%s trophy=%s\n",
                        (unsigned long long)base,
                        (caps & SM_KSTUFF_CAP_SYSDIRPATH) ? "yes" : "no",
                        (caps & SM_KSTUFF_CAP_TROPHY) ? "yes" : "no");
        }

        if (caps == (SM_KSTUFF_CAP_SYSDIRPATH | SM_KSTUFF_CAP_TROPHY)) {
            *base_out = base;
            *caps_out = caps;
            return 0;
        }
        if (caps && !partial_caps) {
            partial_base = base;
            partial_caps = caps;
        }
    }

    if (partial_caps) {
        klog_printf("[DDD][KCAPS] partial match base=0x%llx caps=0x%x\n",
                    (unsigned long long)partial_base, partial_caps);
        *base_out = partial_base;
        *caps_out = partial_caps;
        return 0;
    }

    return -1;
}

/* kstuff detection:
 *   - primary: process list (definitive on kstuff-ng via nexHEN)
 *   - secondary: signature probe (bonus confirmation, kstuff-lite builds)
 *
 * Returns base in *base_out. If signature matched, uses sig base
 * (higher confidence — every byte of two signatures matched).
 * Otherwise uses first PROT_EXEC map below 4GB, matching the earlier
 * Python run that successfully patched turnOffBdDrive. */
static int check_kstuff_loaded(int fd, int32_t pid,
                               const map_record_t *maps, uint32_t map_count,
                               uint64_t *base_out)
{
    /* Process list check first */
    int kstuff_proc = 0;
    {
        process_record_t *p = NULL;
        uint32_t n = 0;
        if (get_process_list(fd, &p, &n) == 0) {
            for (uint32_t i = 0; i < n; i++) {
                p[i].name[PROCESS_NAME_SIZE - 1] = '\0';
                if (strstr(p[i].name, "kstuff")) {
                    klog_printf("[DDD] kstuff process: %s (pid=%d)\n",
                                p[i].name, p[i].pid);
                    kstuff_proc = 1;
                    break;
                }
            }
            free(p);
        }
    }

    /* Signature probe — bonus confidence if firmware has cap row */
    if (find_cap_row()) {
        uint64_t sig_base = 0;
        uint32_t sig_caps = 0;
        if (probe_kstuff_caps(fd, pid, maps, map_count,
                              &sig_base, &sig_caps) == 0) {
            klog_printf("[DDD] kstuff confirmed via signature "
                        "(caps=0x%x) base=0x%llx\n",
                        sig_caps, (unsigned long long)sig_base);
            *base_out = sig_base;
            return 0;
        }
        klog_printf("[DDD] signature probe: no match\n");
    } else {
        klog_printf("[DDD] no capability offsets for fw 0x%08x "
                    "(signature probe skipped)\n", kernel_get_fw_version());
    }

    /* Fallback: process-list kstuff + first PROT_EXEC map below 4GB */
    if (kstuff_proc) {
        klog_printf("[DDD] using first PROT_EXEC map below 4GB as base\n");
        for (uint32_t i = 0; i < map_count; i++) {
            if (!(maps[i].prot & PROT_EXEC)) continue;
            if (maps[i].start >= 0x100000000ULL) continue;
            if (maps[i].start >= maps[i].end) continue;

            uint64_t c = (maps[i].offset == 0)
                         ? maps[i].start
                         : maps[i].start - maps[i].offset;
            if (c == 0) continue;

            klog_printf("[DDD] base from exec map: 0x%llx "
                        "(start=0x%llx offset=0x%llx prot=0x%x)\n",
                        (unsigned long long)c,
                        (unsigned long long)maps[i].start,
                        (unsigned long long)maps[i].offset, maps[i].prot);
            *base_out = c;
            return 0;
        }
        klog_printf("[DDD] no PROT_EXEC map below 4GB found\n");
        return -1;
    }

    klog_printf("[DDD] kstuff NOT detected (no process, no signature)\n");
    return -1;
}

static int target_in_exec_map(const map_record_t *maps, uint32_t n, uint64_t target)
{
    for (uint32_t i = 0; i < n; i++) {
        if (maps[i].start <= target && target < maps[i].end &&
            (maps[i].prot & PROT_EXEC)) {
            klog_printf("[DDD][VERIFY] target=0x%llx in exec map "
                        "[0x%llx, 0x%llx) prot=0x%x\n",
                        (unsigned long long)target,
                        (unsigned long long)maps[i].start,
                        (unsigned long long)maps[i].end, maps[i].prot);
            return 0;
        }
    }
    klog_printf("[DDD][VERIFY] target=0x%llx NOT in any exec map\n",
                (unsigned long long)target);
    return -1;
}

int main(void) {
    uint32_t fw = kernel_get_fw_version();
    klog_printf("[DDD] v0.1.20 native PS5 payload starting; PATCH_ENABLED=%d\n",
                DDD_PATCH_ENABLED);
    klog_printf("[DDD] firmware raw=0x%08x normalized=0x%08x expected=0x%08x\n",
                fw, fw & 0xFFFFFF00u, DDD_EXPECTED_FW);
    if ((fw & 0xFFFFFF00u) != DDD_EXPECTED_FW) {
        notify_user("DDD: unsupported firmware; check firmware version.");
        return 10;
    }

    int fd = connect_debugger();
    if (fd < 0) {
        notify_user("DDD: ps5debug-NG not detected. Run ps5debug-NG, then rerun.");
        return 11;
    }

    int32_t pid = -1;
    if (find_shellcore_pid(fd, &pid) != 0) {
        close(fd);
        notify_user("DDD: SceShellCore not found via ps5debug-NG.");
        return 12;
    }

    map_record_t *maps = NULL; uint32_t count = 0;
    if (get_maps(fd, pid, &maps, &count) != 0) {
        close(fd);
        notify_user("DDD: could not retrieve SceShellCore maps. Restart ps5debug-NG.");
        return 13;
    }

    uint64_t base = 0;
    if (check_kstuff_loaded(fd, pid, maps, count, &base) != 0) {
        free(maps); close(fd);
        notify_user("DDD: kstuff not detected. Load kstuff first, then rerun.");
        return 15;
    }
    klog_printf("[DDD] base=0x%llx\n", (unsigned long long)base);

    uint64_t target = base + DDD_FUNCTION_RVA;
    klog_printf("[DDD] target=0x%llx\n", (unsigned long long)target);

    if (target_in_exec_map(maps, count, target) != 0) {
        free(maps); close(fd);
        notify_user("DDD: target not in exec map. No patch written.");
        return 16;
    }

    free(maps);

#if DDD_PATCH_ENABLED
    {
        uint32_t patch = DDD_PATCH_VALUE;
        klog_printf("[DDD] writing 0x%08x to 0x%llx (pid=%d)\n",
                    patch, (unsigned long long)target, pid);
        int wrc = write_process_memory(fd, pid, target, &patch, sizeof(patch));
        close(fd);
        if (wrc != 0) {
            klog_printf("[DDD] write failed rc=%d\n", wrc);
            notify_user("DDD: patch write failed. Check klog for details.");
            return 17;
        }
        klog_printf("[DDD] patch written successfully\n");
        notify_user("DDD: turnOffBdDrive patched. BD drive should stay powered.");
        return 0;
    }
#else
    close(fd);
    klog_printf("[DDD] patch disabled - verify-only mode, no write performed\n");
    notify_user("DDD: kstuff detected. Patch disabled - no write performed.");
    return 0;
#endif
}