# CE Task Manager

A small Windows CE Task Manager clone written in plain ISO C99 and built with the same GCC cross-toolchain used by `~/cevnc`.

Current features:

- Enumerates running processes with Toolhelp32
- Uses a CE 6.0-oriented shell with summary cards and touch-size action buttons
- Shows PID, thread count, parent PID, and base priority
- Displays current physical memory usage
- Allows terminating the selected process
- Auto-refreshes on a timer and supports manual refresh

Build:

```sh
make
```

Toolchain:

- `/opt/arm-mingw32ce/bin/arm-mingw32ce-gcc`

Output:

- `cetaskmgr.exe`
