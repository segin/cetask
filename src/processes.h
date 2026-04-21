#ifndef PROCESSES_H
#define PROCESSES_H

#include <windows.h>

typedef struct PROCESS_RECORD_TAG {
    DWORD process_id;
    DWORD parent_process_id;
    DWORD thread_count;
    LONG base_priority;
    DWORD memory_base;
    DWORD access_key;
    DWORD module_size;
    DWORD cpu_tenths_percent;
    DWORD working_set_kb;
    DWORD private_kb;
    int has_memory_counters;
    WCHAR exe_name[MAX_PATH];
    WCHAR exe_path[MAX_PATH];
} PROCESS_RECORD;

typedef struct SYSTEM_METRICS_TAG {
    MEMORYSTATUS memory_status;
    DWORD cpu_percent;
} SYSTEM_METRICS;

int ProcessList_Refresh(PROCESS_RECORD** records, size_t* count, SYSTEM_METRICS* metrics);
void ProcessList_Free(PROCESS_RECORD* records);
int ProcessList_Terminate(DWORD process_id, DWORD current_process_id);

#endif
