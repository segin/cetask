#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <tlhelp32.h>
#include "processes.h"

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

static void ProcessList_CloseSnapshot(HANDLE snapshot) {
#if (_WIN32_WCE >= 0x200)
    CloseToolhelp32Snapshot(snapshot);
#else
    CloseHandle(snapshot);
#endif
}

int ProcessList_Refresh(PROCESS_RECORD** records, size_t* count, MEMORYSTATUS* memory_status) {
    HANDLE snapshot;
    PROCESSENTRY32 entry;
    PROCESS_RECORD* next_records;
    size_t capacity;
    size_t used;

    if (!records || !count || !memory_status) {
        return 0;
    }

    *records = NULL;
    *count = 0;

    memset(memory_status, 0, sizeof(*memory_status));
    memory_status->dwLength = sizeof(*memory_status);
    GlobalMemoryStatus(memory_status);

    snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return 0;
    }

    capacity = 16;
    used = 0;
    next_records = (PROCESS_RECORD*)malloc(capacity * sizeof(PROCESS_RECORD));
    if (!next_records) {
        ProcessList_CloseSnapshot(snapshot);
        return 0;
    }

    memset(&entry, 0, sizeof(entry));
    entry.dwSize = sizeof(entry);

    if (Process32First(snapshot, &entry)) {
        do {
            if (used == capacity) {
                PROCESS_RECORD* grown;
                size_t next_capacity;

                next_capacity = capacity * 2;
                grown = (PROCESS_RECORD*)realloc(next_records, next_capacity * sizeof(PROCESS_RECORD));
                if (!grown) {
                    free(next_records);
                    ProcessList_CloseSnapshot(snapshot);
                    return 0;
                }
                next_records = grown;
                capacity = next_capacity;
            }

            next_records[used].process_id = entry.th32ProcessID;
            next_records[used].parent_process_id = entry.th32ParentProcessID;
            next_records[used].thread_count = entry.cntThreads;
            next_records[used].base_priority = entry.pcPriClassBase;
            next_records[used].memory_base = entry.th32MemoryBase;
            next_records[used].access_key = entry.th32AccessKey;
            lstrcpyn(next_records[used].exe_name, entry.szExeFile, MAX_PATH);
            used++;

            memset(&entry, 0, sizeof(entry));
            entry.dwSize = sizeof(entry);
        } while (Process32Next(snapshot, &entry));
    }

    ProcessList_CloseSnapshot(snapshot);

    qsort(next_records, used, sizeof(PROCESS_RECORD), ProcessRecord_Compare);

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
