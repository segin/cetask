# Architecture Overview

This document describes the current architecture of `cetask`, a native Windows CE task manager clone written in ISO C99 and cross-compiled for ARM using `arm-mingw32ce`.

## 1. Project Structure

```text
cetask/
├── src/
│   ├── main.c         # Win32/WinCE UI shell, message loop, layout, painting, user actions
│   ├── processes.c    # Process enumeration and termination through Toolhelp32/OpenProcess
│   ├── processes.h    # Shared process record type and process API
│   ├── resources.rc   # WinCE resource script
│   ├── resource.h     # Resource identifiers
│   ├── app.ico        # Embedded application icon (16x16 and 32x32 only)
│   └── app-icon.svg   # Editable source for the icon
├── Makefile           # Cross-build entrypoint
├── README.md          # Short project overview and build instructions
└── ARCHITECTURE.md    # This document
```

Notes:
- Generated artifacts such as `*.o`, `src/resources.o`, and `cetaskmgr.exe` are build outputs, not source architecture.
- The codebase is intentionally flat and small; there are no extra layers beyond the UI shell and the process-access module.

## 2. High-Level System Diagram

```text
[User]
  |
  v
[WinCE GUI Window / main.c]
  |  refresh timer, selection state, buttons, list view, custom paint
  v
[Process Service / processes.c]
  |  Toolhelp snapshot + OpenProcess/TerminateProcess
  v
[Windows CE Kernel + Process APIs]
```

Data flow:
- `main.c` owns the window, message loop, and current application state.
- On startup and every timer tick, `main.c` calls `ProcessList_Refresh(...)`.
- `processes.c` snapshots current processes, fills an in-memory `PROCESS_RECORD[]`, and returns memory usage via `GlobalMemoryStatus`.
- `main.c` renders that data into the list view and summary cards.
- When the user requests `End Task`, `main.c` calls `ProcessList_Terminate(...)`, then refreshes the view.

## 3. Core Components

### 3.1. UI Shell

Name: Native WinCE UI

Description:
- Creates the main top-level window with `WinMain`, `RegisterClass`, and the standard message loop.
- Owns `APP_STATE`, which is the central in-memory state container for the whole application.
- Builds and lays out the list view and action buttons.
- Handles visual presentation, including custom header/cards/footer painting and owner-drawn buttons.
- Converts process/memory snapshots into user-facing strings.

Key file:
- `src/main.c`

Technologies:
- Win32/Windows CE windowing APIs
- Common Controls (`commctrl`)
- GDI drawing primitives
- Unicode WinCE build

Important responsibilities inside `main.c`:
- Startup and shutdown: `WinMain`, `App_RegisterClass`, `WM_CREATE`, `WM_DESTROY`
- Refresh cycle: `App_Refresh`
- Selection model: `App_GetSelectedProcess`, `App_UpdateSelectionDetails`
- Layout: `App_Layout`
- Rendering: `App_Paint`, `App_DrawHeader`, `App_DrawCard`, `App_DrawFooter`, `App_DrawButton`

### 3.2. Process Access Layer

Name: Process List Service

Description:
- Encapsulates all direct process enumeration and termination logic.
- Keeps WinCE Toolhelp/OpenProcess details out of the UI code.
- Returns a heap-allocated array of `PROCESS_RECORD` items sorted by executable name, then PID.

Key files:
- `src/processes.c`
- `src/processes.h`

Technologies:
- `CreateToolhelp32Snapshot`
- `Process32First` / `Process32Next`
- `OpenProcess`
- `TerminateProcess`
- `GlobalMemoryStatus`

Public API:
- `ProcessList_Refresh(...)`
- `ProcessList_Free(...)`
- `ProcessList_Terminate(...)`

### 3.3. Resource Layer

Name: Embedded Resources

Description:
- Embeds the application icon into the executable.
- Defines numeric resource identifiers shared between C code and the resource compiler.

Key files:
- `src/resources.rc`
- `src/resource.h`
- `src/app.ico`

## 4. Data Model

This project has no persistent database. All runtime data is transient and stored in memory.

### 4.1. `PROCESS_RECORD`

Defined in:
- `src/processes.h`

Fields:
- `process_id`
- `parent_process_id`
- `thread_count`
- `base_priority`
- `memory_base`
- `access_key`
- `exe_name`

Purpose:
- Represents one row in the task list and the associated detail view.

### 4.2. `APP_STATE`

Defined in:
- `src/main.c`

Purpose:
- Central UI/session state for the running application.

Contains:
- Window/control handles
- Fonts
- Current `PROCESS_RECORD*` buffer and item count
- Current process ID for self-protection
- Last memory snapshot
- Last refresh timestamp
- Cached layout rectangles
- Preformatted UI strings

## 5. External Integrations / APIs

This project does not use network services or third-party web APIs.

External dependencies are platform/toolchain dependencies only:

### 5.1. Windows CE OS APIs

Purpose:
- Process enumeration, process termination, memory status, windowing, controls, drawing

Integration method:
- Native Win32/WinCE API calls

### 5.2. GCC-based WinCE Toolchain

Purpose:
- Cross-compiles the application on the host system for Windows CE ARM targets

Integration method:
- Local build via `Makefile`

Toolchain path:
- `/opt/arm-mingw32ce/bin/arm-mingw32ce-gcc`

## 6. Build & Deployment

Build system:
- `Makefile`

Compiler:
- `arm-mingw32ce-gcc`

Resource compiler:
- `arm-mingw32ce-windres`

Output:
- `cetaskmgr.exe`

Link inputs:
- `-lcommctrl`
- `-ltoolhelp`
- `-lcoredll`
- `-static-libgcc`

Target characteristics:
- Windows CE executable
- ARMv4 target from the current toolchain
- Unicode build

Deployment model:
- Copy `cetaskmgr.exe` to the target Windows CE device or emulator and launch it there.

## 7. Security Considerations

This is a local native utility, so the main security concerns are OS-facing rather than network-facing.

Relevant constraints:
- The app can attempt to terminate other processes via `TerminateProcess`.
- `ProcessList_Terminate(...)` explicitly blocks terminating PID `0` and the current app process.
- Actual process termination rights still depend on Windows CE OS permissions and process protections.

Non-goals:
- No authentication
- No authorization layer beyond OS-level process permissions
- No local persistence or credential handling

## 8. Development & Testing Environment

Local development flow:
1. Edit sources under `src/`
2. Run `make`
3. Copy `cetaskmgr.exe` to a CE target for runtime validation

Current verification level:
- Build verification is performed locally via `make`
- Runtime verification depends on an external CE device or emulator

Testing approach:
- No dedicated automated test suite yet
- Current confidence comes from successful cross-compilation and manual inspection of the code paths

## 9. Architectural Constraints

- Plain C only; no C++ runtime or framework layer
- Small single-executable design
- No dynamic plugin system
- No persistence layer
- No dependency manager beyond the cross-toolchain and standard WinCE libraries
- UI and rendering live in one file today (`main.c`), which keeps the project simple but couples presentation, layout, and interaction logic

## 10. Future Considerations / Roadmap

Likely next architectural changes:
- Split `main.c` if the UI grows further
  - candidate seams: layout, paint theme, control wiring, command handlers
- Add a real platform test loop using a CE emulator/device
- Add optional sorting/filtering/search without mixing that logic into the process access layer
- Add safer process metadata collection only if the CE APIs prove reliable on target hardware

## 11. Project Identification

Project Name:
- CE Task Manager

Repository Role:
- Native Windows CE task manager clone / process monitor

Primary Language:
- ISO C99

Primary Platform:
- Windows CE 6.0-oriented UI, built with `arm-mingw32ce`

Date of Last Update:
- 2026-04-19

## 12. Glossary

WinCE:
- Windows CE

Toolhelp:
- Windows API family used to snapshot and enumerate processes, threads, and related system objects

`PROCESS_RECORD`:
- Project-local struct representing one running process in the UI

`APP_STATE`:
- Project-local struct holding all runtime UI state
