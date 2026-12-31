// Snapshot of one process, not of its descendants. Units are nanoseconds and
// bytes. Identity is an OS-specific birth marker, not a wall-clock timestamp.
#include <stdint.h>

typedef struct {
    uint64_t birth, user_ns, kernel_ns, resident_bytes;
} usage;

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <psapi.h>
static uint64_t ticks(FILETIME t) {
    return ((uint64_t)t.dwHighDateTime << 32) | t.dwLowDateTime;
}
int32_t bproc_sample(uint32_t pid, usage *result) {
    HANDLE p = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);
    if (!p) return 0;
    FILETIME birth, end, kernel, user;
    PROCESS_MEMORY_COUNTERS counters;
    int good = GetProcessTimes(p, &birth, &end, &kernel, &user) &&
               GetProcessMemoryInfo(p, &counters, sizeof counters);
    if (good) {
        result->birth = ticks(birth);
        result->user_ns = ticks(user) * 100;
        result->kernel_ns = ticks(kernel) * 100;
        result->resident_bytes = counters.WorkingSetSize;
    }
    CloseHandle(p);
    return good;
}
#elif defined(__APPLE__)
#include <libproc.h>
#include <mach/mach_time.h>
int32_t bproc_sample(uint32_t pid, usage *result) {
    struct proc_taskallinfo state;
    mach_timebase_info_data_t timebase;
    if (pid > INT32_MAX || proc_pidinfo((int)pid, PROC_PIDTASKALLINFO, 0,
        &state, sizeof state) != sizeof state || mach_timebase_info(&timebase) ||
        timebase.denom == 0) return 0;
    result->birth = state.pbsd.pbi_start_tvsec * 1000000ull + state.pbsd.pbi_start_tvusec;
    result->user_ns = (__uint128_t)state.ptinfo.pti_total_user * timebase.numer / timebase.denom;
    result->kernel_ns = (__uint128_t)state.ptinfo.pti_total_system * timebase.numer / timebase.denom;
    result->resident_bytes = state.ptinfo.pti_resident_size;
    return 1;
}
#elif defined(__linux__)
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
static uint64_t ns(uint64_t ticks, uint64_t hz) {
    return ticks / hz * 1000000000ull + ticks % hz * 1000000000ull / hz;
}
int32_t bproc_sample(uint32_t pid, usage *result) {
    char path[48], record[4096];
    snprintf(path, sizeof path, "/proc/%u/stat", pid);
    FILE *f = fopen(path, "re");
    if (!f) return 0;
    size_t n = fread(record, 1, sizeof record - 1, f);
    int ok = !ferror(f);
    fclose(f);
    record[n] = 0;
    // comm (field 2) may itself contain spaces, newlines and ')'.
    char *p = strrchr(record, ')');
    if (!ok || !p || p[1] != ' ') return 0;
    p += 2;
    long hz = sysconf(_SC_CLK_TCK), page = sysconf(_SC_PAGESIZE);
    if (hz <= 0 || page <= 0) return 0;
    uint64_t hz_u = (uint64_t)hz;
    uint64_t page_u = (uint64_t)page;
    for (int field = 3; field <= 24; ++field) {
        char *stop = strchr(p, ' ');
        if (!stop || stop == p) return 0;
        if (field == 14 || field == 15 || field == 22 || field == 24) {
            char *end;
            errno = 0;
            uint64_t v = strtoull(p, &end, 10);
            if (errno == ERANGE || end != stop || *p == '-') return 0;
            if (field == 14) result->user_ns = ns(v, hz_u);
            if (field == 15) result->kernel_ns = ns(v, hz_u);
            if (field == 22) result->birth = v;
            if (field == 24) {
                if (v > UINT64_MAX / page_u) return 0;
                result->resident_bytes = v * page_u;
            }
        }
        p = stop + 1;
    }
    return 1;
}
#else
int32_t bproc_sample(uint32_t pid, usage *result) { (void)pid; (void)result; return 0; }
#endif
