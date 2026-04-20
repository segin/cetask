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
    WCHAR exe_name[MAX_PATH];
} PROCESS_RECORD;

int ProcessList_Refresh(PROCESS_RECORD** records, size_t* count, MEMORYSTATUS* memory_status);
void ProcessList_Free(PROCESS_RECORD* records);
int ProcessList_Terminate(DWORD process_id, DWORD current_process_id);

#endif
