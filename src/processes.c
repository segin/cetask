#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <tlhelp32.h>
#include <psapi.h>
#include "processes.h"

typedef struct PROCESS_TIME_SAMPLE_TAG {
    DWORD process_id;
    ULONGLONG total_time;
} PROCESS_TIME_SAMPLE;

typedef BOOL (WINAPI *PFN_GETPROCESSMEMORYINFO)(HANDLE, PPROCESS_MEMORY_COUNTERS, DWORD);
typedef BOOL (WINAPI *PFN_GETPROCESSTIMES)(HANDLE, LPFILETIME, LPFILETIME, LPFILETIME, LPFILETIME);
typedef BOOL (WINAPI *PFN_GETSYSTEMTIMES)(LPFILETIME, LPFILETIME, LPFILETIME);

static PFN_GETPROCESSMEMORYINFO g_get_process_memory_info = NULL;
static PFN_GETPROCESSTIMES g_get_process_times = NULL;
static PFN_GETSYSTEMTIMES g_get_system_times = NULL;
static int g_memory_probe_initialized = 0;
static DWORD g_processor_count = 1;
static ULONGLONG g_previous_system_total = 0;
static ULONGLONG g_previous_system_idle = 0;
static int g_have_previous_system_times = 0;
static PROCESS_TIME_SAMPLE* g_previous_samples = NULL;
static size_t g_previous_sample_count = 0;

static ULONGLONG ProcessList_FileTimeToUInt64(const FILETIME* value) {
    ULARGE_INTEGER merged;

    merged.LowPart = value->dwLowDateTime;
    merged.HighPart = value->dwHighDateTime;
    return merged.QuadPart;
}

static int ProcessRecord_Compare(const void* left, const void* right) {
    const PROCESS_RECORD* a;
    const PROCESS_RECORD* b;
    int result;

    a = (const PROCESS_RECORD*)left;
    b = (const PROCESS_RECORD*)right;

    result = lstrcmpi(a->exe_name, b->exe_name);
    if (result != 0) {
        return result;
    }

    if (a->process_id < b->process_id) {
        return -1;
    }
    if (a->process_id > b->process_id) {
        return 1;
    }
    return 0;
}

static void ProcessList_InitSystemInfo(void) {
    SYSTEM_INFO system_info;

    if (g_processor_count != 1) {
        return;
    }

    memset(&system_info, 0, sizeof(system_info));
    GetSystemInfo(&system_info);
    if (system_info.dwNumberOfProcessors != 0) {
        g_processor_count = system_info.dwNumberOfProcessors;
    }
}

static void ProcessList_InitMemoryProbe(void) {
    HMODULE module;
    HMODULE core_module;

    if (g_memory_probe_initialized) {
        return;
    }

    g_memory_probe_initialized = 1;

    module = LoadLibrary(TEXT("psapi.dll"));
    if (module) {
        g_get_process_memory_info = (PFN_GETPROCESSMEMORYINFO)GetProcAddress(module, TEXT("GetProcessMemoryInfo"));
    }

    core_module = LoadLibrary(TEXT("coredll.dll"));
    if (core_module) {
        if (!g_get_process_memory_info) {
            g_get_process_memory_info = (PFN_GETPROCESSMEMORYINFO)GetProcAddress(core_module, TEXT("GetProcessMemoryInfo"));
        }
        g_get_process_times = (PFN_GETPROCESSTIMES)GetProcAddress(core_module, TEXT("GetProcessTimes"));
        g_get_system_times = (PFN_GETSYSTEMTIMES)GetProcAddress(core_module, TEXT("GetSystemTimes"));
    }
}

static void ProcessList_CloseSnapshot(HANDLE snapshot) {
#if (_WIN32_WCE >= 0x200)
    CloseToolhelp32Snapshot(snapshot);
#else
    CloseHandle(snapshot);
#endif
}

static PROCESS_TIME_SAMPLE* ProcessList_FindPreviousSample(DWORD process_id) {
    size_t index;

    for (index = 0; index < g_previous_sample_count; ++index) {
        if (g_previous_samples[index].process_id == process_id) {
            return &g_previous_samples[index];
        }
    }
    return NULL;
}

static int ProcessList_LoadModuleInfo(DWORD process_id, PROCESS_RECORD* record) {
    HANDLE snapshot;
    MODULEENTRY32 module_entry;

    snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE, process_id);
    if (snapshot == INVALID_HANDLE_VALUE) {
        record->exe_path[0] = 0;
        record->module_size = 0;
        return 0;
    }

    memset(&module_entry, 0, sizeof(module_entry));
    module_entry.dwSize = sizeof(module_entry);

    if (!Module32First(snapshot, &module_entry)) {
        ProcessList_CloseSnapshot(snapshot);
        record->exe_path[0] = 0;
        record->module_size = 0;
        return 0;
    }

    lstrcpyn(record->exe_path, module_entry.szExePath, MAX_PATH);
    record->module_size = module_entry.modBaseSize;
    ProcessList_CloseSnapshot(snapshot);
    return 1;
}

static void ProcessList_LoadRuntimeMetrics(PROCESS_RECORD* record, ULONGLONG system_delta_total, PROCESS_TIME_SAMPLE* current_sample) {
    HANDLE process_handle;
    FILETIME creation_time;
    FILETIME exit_time;
    FILETIME kernel_time;
    FILETIME user_time;

    record->cpu_tenths_percent = 0;
    record->working_set_kb = 0;
    record->private_kb = 0;
    record->has_memory_counters = 0;

    process_handle = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, record->process_id);
    if (!process_handle) {
        process_handle = OpenProcess(PROCESS_QUERY_INFORMATION, FALSE, record->process_id);
    }
    if (!process_handle) {
        current_sample->process_id = record->process_id;
        current_sample->total_time = 0;
        return;
    }

    memset(&creation_time, 0, sizeof(creation_time));
    memset(&exit_time, 0, sizeof(exit_time));
    memset(&kernel_time, 0, sizeof(kernel_time));
    memset(&user_time, 0, sizeof(user_time));

    current_sample->process_id = record->process_id;
    current_sample->total_time = 0;

    if (g_get_process_times &&
        g_get_process_times(process_handle, &creation_time, &exit_time, &kernel_time, &user_time)) {
        PROCESS_TIME_SAMPLE* previous_sample;
        ULONGLONG process_total;

        process_total = ProcessList_FileTimeToUInt64(&kernel_time) + ProcessList_FileTimeToUInt64(&user_time);
        current_sample->total_time = process_total;

        previous_sample = ProcessList_FindPreviousSample(record->process_id);
        if (previous_sample && previous_sample->total_time <= process_total && system_delta_total != 0) {
            ULONGLONG process_delta;
            DWORD cpu_tenths_percent;

            process_delta = process_total - previous_sample->total_time;
            cpu_tenths_percent = (DWORD)((process_delta * (ULONGLONG)g_processor_count * 1000ULL) / system_delta_total);
            if (cpu_tenths_percent > 9999U) {
                cpu_tenths_percent = 9999U;
            }
            record->cpu_tenths_percent = cpu_tenths_percent;
        }
    }

    if (g_get_process_memory_info) {
        PROCESS_MEMORY_COUNTERS_EX counters;

        memset(&counters, 0, sizeof(counters));
        counters.cb = sizeof(counters);

        if (g_get_process_memory_info(process_handle, (PPROCESS_MEMORY_COUNTERS)&counters, sizeof(counters))) {
            record->working_set_kb = counters.WorkingSetSize / 1024U;
            record->private_kb = counters.PrivateUsage / 1024U;
            record->has_memory_counters = 1;
        }
    }

    CloseHandle(process_handle);
}

int ProcessList_Refresh(PROCESS_RECORD** records, size_t* count, SYSTEM_METRICS* metrics) {
    HANDLE snapshot;
    PROCESSENTRY32 entry;
    PROCESS_RECORD* next_records;
    PROCESS_TIME_SAMPLE* current_samples;
    size_t capacity;
    size_t used;
    FILETIME idle_time;
    FILETIME kernel_time;
    FILETIME user_time;
    ULONGLONG current_system_idle;
    ULONGLONG current_system_total;
    ULONGLONG system_delta_idle;
    ULONGLONG system_delta_total;

    if (!records || !count || !metrics) {
        return 0;
    }

    ProcessList_InitMemoryProbe();
    ProcessList_InitSystemInfo();

    *records = NULL;
    *count = 0;

    memset(metrics, 0, sizeof(*metrics));
    metrics->memory_status.dwLength = sizeof(metrics->memory_status);
    GlobalMemoryStatus(&metrics->memory_status);

    memset(&idle_time, 0, sizeof(idle_time));
    memset(&kernel_time, 0, sizeof(kernel_time));
    memset(&user_time, 0, sizeof(user_time));
    current_system_idle = 0;
    current_system_total = 0;
    system_delta_idle = 0;
    system_delta_total = 0;

    if (g_get_system_times &&
        g_get_system_times(&idle_time, &kernel_time, &user_time)) {
        current_system_idle = ProcessList_FileTimeToUInt64(&idle_time);
        current_system_total = ProcessList_FileTimeToUInt64(&kernel_time) + ProcessList_FileTimeToUInt64(&user_time);

        if (g_have_previous_system_times &&
            current_system_total >= g_previous_system_total &&
            current_system_idle >= g_previous_system_idle) {
            ULONGLONG busy_delta;

            system_delta_total = current_system_total - g_previous_system_total;
            system_delta_idle = current_system_idle - g_previous_system_idle;
            busy_delta = (system_delta_total >= system_delta_idle) ? (system_delta_total - system_delta_idle) : 0;

            if (system_delta_total != 0) {
                metrics->cpu_percent = (DWORD)((busy_delta * 100ULL) / system_delta_total);
            }
        }

        g_previous_system_idle = current_system_idle;
        g_previous_system_total = current_system_total;
        g_have_previous_system_times = 1;
    }

    snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return 0;
    }

    capacity = 16;
    used = 0;
    next_records = (PROCESS_RECORD*)malloc(capacity * sizeof(PROCESS_RECORD));
    current_samples = (PROCESS_TIME_SAMPLE*)malloc(capacity * sizeof(PROCESS_TIME_SAMPLE));
    if (!next_records) {
        ProcessList_CloseSnapshot(snapshot);
        return 0;
    }
    if (!current_samples) {
        free(next_records);
        ProcessList_CloseSnapshot(snapshot);
        return 0;
    }

    memset(&entry, 0, sizeof(entry));
    entry.dwSize = sizeof(entry);

    if (Process32First(snapshot, &entry)) {
        do {
            if (used == capacity) {
                PROCESS_RECORD* grown;
                PROCESS_TIME_SAMPLE* grown_samples;
                size_t next_capacity;

                next_capacity = capacity * 2;
                grown = (PROCESS_RECORD*)realloc(next_records, next_capacity * sizeof(PROCESS_RECORD));
                if (!grown) {
                    free(next_records);
                    free(current_samples);
                    ProcessList_CloseSnapshot(snapshot);
                    return 0;
                }
                grown_samples = (PROCESS_TIME_SAMPLE*)realloc(current_samples, next_capacity * sizeof(PROCESS_TIME_SAMPLE));
                if (!grown_samples) {
                    free(grown);
                    free(current_samples);
                    ProcessList_CloseSnapshot(snapshot);
                    return 0;
                }
                next_records = grown;
                current_samples = grown_samples;
                capacity = next_capacity;
            }

            next_records[used].process_id = entry.th32ProcessID;
            next_records[used].parent_process_id = entry.th32ParentProcessID;
            next_records[used].thread_count = entry.cntThreads;
            next_records[used].base_priority = entry.pcPriClassBase;
            next_records[used].memory_base = entry.th32MemoryBase;
            next_records[used].access_key = entry.th32AccessKey;
            lstrcpyn(next_records[used].exe_name, entry.szExeFile, MAX_PATH);
            next_records[used].exe_path[0] = 0;
            next_records[used].module_size = 0;
            ProcessList_LoadModuleInfo(entry.th32ProcessID, &next_records[used]);
            ProcessList_LoadRuntimeMetrics(&next_records[used], system_delta_total, &current_samples[used]);
            used++;

            memset(&entry, 0, sizeof(entry));
            entry.dwSize = sizeof(entry);
        } while (Process32Next(snapshot, &entry));
    }

    ProcessList_CloseSnapshot(snapshot);

    qsort(next_records, used, sizeof(PROCESS_RECORD), ProcessRecord_Compare);

    if (g_previous_samples) {
        free(g_previous_samples);
    }
    g_previous_samples = current_samples;
    g_previous_sample_count = used;

    *records = next_records;
    *count = used;
    return 1;
}

void ProcessList_Free(PROCESS_RECORD* records) {
    if (records) {
        free(records);
    }
}

int ProcessList_Terminate(DWORD process_id, DWORD current_process_id) {
    HANDLE process_handle;

    if (process_id == 0 || process_id == current_process_id) {
        return 0;
    }

    process_handle = OpenProcess(PROCESS_TERMINATE, FALSE, process_id);
    if (!process_handle) {
        return 0;
    }

    if (!TerminateProcess(process_handle, 0)) {
        CloseHandle(process_handle);
        return 0;
    }

    CloseHandle(process_handle);
    return 1;
}
