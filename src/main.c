#include <windows.h>
#include <commctrl.h>
#include <stdio.h>
#include <string.h>
#include "processes.h"
#include "resource.h"

#define APP_CLASS_NAME TEXT("CETaskMgrWindow")
#define APP_TITLE TEXT("Task Manager CE")
#define APP_SUBTITLE TEXT("Windows CE 6.0 process monitor")

#define IDC_LIST_PROCESSES 1001
#define IDC_BUTTON_REFRESH 1002
#define IDC_BUTTON_ENDTASK 1003
#define IDC_BUTTON_EXIT 1004

#define IDT_AUTO_REFRESH 2001
#define AUTO_REFRESH_MS 4000
#define HISTORY_CAPACITY 32

typedef struct APP_STATE_TAG {
    HINSTANCE instance;
    HWND window;
    HICON small_icon;
    HICON large_icon;
    HWND list;
    HWND refresh_button;
    HWND end_task_button;
    HWND exit_button;
    HFONT title_font;
    HFONT subtitle_font;
    HFONT body_font;
    HFONT small_font;
    HFONT button_font;
    PROCESS_RECORD* processes;
    size_t process_count;
    DWORD current_process_id;
    SYSTEM_METRICS system_metrics;
    SYSTEMTIME last_refresh_time;
    int has_refresh_time;
    int compact_layout;
    RECT header_rect;
    RECT process_card_rect;
    RECT cpu_card_rect;
    RECT memory_card_rect;
    RECT list_rect;
    RECT footer_rect;
    DWORD cpu_history[HISTORY_CAPACITY];
    DWORD memory_history[HISTORY_CAPACITY];
    int history_count;
    int history_next;
    WCHAR process_count_text[32];
    WCHAR cpu_text[48];
    WCHAR memory_text[64];
    WCHAR refresh_text[32];
    WCHAR detail_text[512];
    WCHAR status_text[160];
} APP_STATE;

static const COLORREF APP_COLOR_BACKGROUND = RGB(239, 244, 247);
static const COLORREF APP_COLOR_PANEL = RGB(255, 255, 255);
static const COLORREF APP_COLOR_PANEL_SOFT = RGB(246, 250, 252);
static const COLORREF APP_COLOR_ACCENT = RGB(28, 118, 136);
static const COLORREF APP_COLOR_ACCENT_LIGHT = RGB(214, 234, 239);
static const COLORREF APP_COLOR_CPU = RGB(202, 118, 50);
static const COLORREF APP_COLOR_CPU_LIGHT = RGB(243, 226, 210);
static const COLORREF APP_COLOR_MEMORY = RGB(49, 138, 104);
static const COLORREF APP_COLOR_MEMORY_LIGHT = RGB(214, 236, 224);
static const COLORREF APP_COLOR_BORDER = RGB(196, 210, 217);
static const COLORREF APP_COLOR_TEXT = RGB(36, 49, 58);
static const COLORREF APP_COLOR_MUTED = RGB(102, 117, 126);
static const COLORREF APP_COLOR_DANGER = RGB(191, 74, 72);
static const COLORREF APP_COLOR_DANGER_DARK = RGB(160, 54, 53);
static const COLORREF APP_COLOR_BUTTON_NEUTRAL = RGB(114, 128, 136);
static const COLORREF APP_COLOR_BUTTON_NEUTRAL_DARK = RGB(89, 101, 110);

static HFONT App_CreateUiFont(HWND window, int point_size, int weight) {
    HDC hdc;
    LOGFONT log_font;
    int dpi_y;
    int pixel_height;

    hdc = GetDC(window);
    memset(&log_font, 0, sizeof(log_font));
    dpi_y = GetDeviceCaps(hdc, LOGPIXELSY);
    pixel_height = (point_size * dpi_y) / 72;
    if (pixel_height <= 0) {
        pixel_height = point_size;
    }
    log_font.lfHeight = -pixel_height;
    log_font.lfWeight = weight;
    ReleaseDC(window, hdc);

    lstrcpy(log_font.lfFaceName, TEXT("Tahoma"));
    return CreateFontIndirect(&log_font);
}

static HFONT App_FallbackFont(HFONT candidate, int stock_object) {
    if (candidate) {
        return candidate;
    }
    return (HFONT)GetStockObject(stock_object);
}

static void App_DeleteFont(HFONT font) {
    HGDIOBJ gui_font;
    HGDIOBJ system_font;

    gui_font = GetStockObject(DEFAULT_GUI_FONT);
    system_font = GetStockObject(SYSTEM_FONT);

    if (font && font != gui_font && font != system_font) {
        DeleteObject(font);
    }
}

static void App_CreateFonts(APP_STATE* app) {
    app->title_font = App_FallbackFont(App_CreateUiFont(app->window, 15, FW_BOLD), DEFAULT_GUI_FONT);
    app->subtitle_font = App_FallbackFont(App_CreateUiFont(app->window, 8, FW_NORMAL), DEFAULT_GUI_FONT);
    app->body_font = App_FallbackFont(App_CreateUiFont(app->window, 9, FW_NORMAL), DEFAULT_GUI_FONT);
    app->small_font = App_FallbackFont(App_CreateUiFont(app->window, 8, FW_NORMAL), SYSTEM_FONT);
    app->button_font = App_FallbackFont(App_CreateUiFont(app->window, 9, FW_BOLD), DEFAULT_GUI_FONT);
}

static void App_DestroyFonts(APP_STATE* app) {
    App_DeleteFont(app->title_font);
    App_DeleteFont(app->subtitle_font);
    App_DeleteFont(app->body_font);
    App_DeleteFont(app->small_font);
    App_DeleteFont(app->button_font);
}

static void App_LoadWindowIcons(APP_STATE* app) {
    app->small_icon = (HICON)LoadImage(app->instance, MAKEINTRESOURCE(IDI_APPICON), IMAGE_ICON, 16, 16, 0);
    app->large_icon = (HICON)LoadImage(app->instance, MAKEINTRESOURCE(IDI_APPICON), IMAGE_ICON, 32, 32, 0);

    if (!app->small_icon) {
        app->small_icon = LoadIcon(app->instance, MAKEINTRESOURCE(IDI_APPICON));
    }
    if (!app->large_icon) {
        app->large_icon = LoadIcon(app->instance, MAKEINTRESOURCE(IDI_APPICON));
    }

    if (app->small_icon) {
        SendMessage(app->window, WM_SETICON, ICON_SMALL, (LPARAM)app->small_icon);
    }
    if (app->large_icon) {
        SendMessage(app->window, WM_SETICON, ICON_BIG, (LPARAM)app->large_icon);
    }
}

static void App_DestroyWindowIcons(APP_STATE* app) {
    if (app->small_icon && app->small_icon != app->large_icon) {
        DestroyIcon(app->small_icon);
    }
    if (app->large_icon) {
        DestroyIcon(app->large_icon);
    }
    app->small_icon = NULL;
    app->large_icon = NULL;
}

static void App_SetChildFont(HWND control, HFONT font) {
    if (control && font) {
        SendMessage(control, WM_SETFONT, (WPARAM)font, MAKELPARAM(TRUE, 0));
    }
}

static void App_SetStatus(APP_STATE* app, LPCTSTR message) {
    lstrcpyn(app->status_text, message, sizeof(app->status_text) / sizeof(app->status_text[0]));
    InvalidateRect(app->window, &app->footer_rect, FALSE);
}

static void App_PushHistorySample(APP_STATE* app, DWORD cpu_percent, DWORD memory_percent) {
    app->cpu_history[app->history_next] = cpu_percent;
    app->memory_history[app->history_next] = memory_percent;
    app->history_next = (app->history_next + 1) % HISTORY_CAPACITY;

    if (app->history_count < HISTORY_CAPACITY) {
        app->history_count++;
    }
}

static DWORD App_GetHistoryValue(const DWORD* history, int count, int next, int index) {
    if (count < HISTORY_CAPACITY) {
        return history[index];
    }
    return history[(next + index) % HISTORY_CAPACITY];
}

static void App_FormatRefreshText(const SYSTEMTIME* time_value, WCHAR* buffer) {
    wsprintf(
        buffer,
        TEXT("%02u:%02u:%02u"),
        (unsigned int)time_value->wHour,
        (unsigned int)time_value->wMinute,
        (unsigned int)time_value->wSecond
    );
}

static void App_FormatCompactSize(WCHAR* buffer, DWORD kilobytes) {
    if (kilobytes >= 1024U * 1024U) {
        DWORD value_tenths;

        value_tenths = kilobytes / 1024U;
        value_tenths = (value_tenths * 10U) / 1024U;
        wsprintf(buffer, TEXT("%lu.%luG"), value_tenths / 10U, value_tenths % 10U);
    } else if (kilobytes >= 1024U) {
        DWORD value_tenths;

        value_tenths = (kilobytes * 10U) / 1024U;
        wsprintf(buffer, TEXT("%lu.%luM"), value_tenths / 10U, value_tenths % 10U);
    } else {
        wsprintf(buffer, TEXT("%luK"), kilobytes);
    }
}

static void App_FormatCpuTenths(WCHAR* buffer, DWORD cpu_tenths_percent) {
    wsprintf(buffer, TEXT("%lu.%lu"), cpu_tenths_percent / 10U, cpu_tenths_percent % 10U);
}

static void App_UpdateSummaryText(APP_STATE* app) {
    DWORD total_mb;
    DWORD free_mb;

    total_mb = app->system_metrics.memory_status.dwTotalPhys / (1024UL * 1024UL);
    free_mb = app->system_metrics.memory_status.dwAvailPhys / (1024UL * 1024UL);

    wsprintf(app->process_count_text, TEXT("%u active"), (unsigned int)app->process_count);
    wsprintf(app->cpu_text, TEXT("%lu%% total"), app->system_metrics.cpu_percent);
    wsprintf(
        app->memory_text,
        TEXT("%lu%% load (%lu/%lu MB free)"),
        app->system_metrics.memory_status.dwMemoryLoad,
        free_mb,
        total_mb
    );

    if (app->has_refresh_time) {
        App_FormatRefreshText(&app->last_refresh_time, app->refresh_text);
    } else {
        lstrcpy(app->refresh_text, TEXT("Waiting"));
    }
}

static PROCESS_RECORD* App_GetSelectedProcess(APP_STATE* app) {
    int selected_index;
    LVITEM item;

    selected_index = ListView_GetNextItem(app->list, -1, LVNI_SELECTED);
    if (selected_index < 0) {
        return NULL;
    }

    memset(&item, 0, sizeof(item));
    item.mask = LVIF_PARAM;
    item.iItem = selected_index;

    if (!ListView_GetItem(app->list, &item)) {
        return NULL;
    }

    if ((size_t)item.lParam >= app->process_count) {
        return NULL;
    }

    return &app->processes[(size_t)item.lParam];
}

static void App_UpdateSelectionDetails(APP_STATE* app) {
    PROCESS_RECORD* selected;
    WCHAR cpu_buffer[24];
    WCHAR working_set_buffer[24];
    WCHAR private_buffer[24];
    WCHAR image_buffer[24];
    const WCHAR* path_text;

    selected = App_GetSelectedProcess(app);
    if (!selected) {
        lstrcpy(
            app->detail_text,
            TEXT("No process selected.\nChoose a task to inspect its executable path, CPU sample, image size, thread count, and optional memory counters.")
        );
        EnableWindow(app->end_task_button, FALSE);
        InvalidateRect(app->window, &app->footer_rect, FALSE);
        return;
    }

    App_FormatCpuTenths(cpu_buffer, selected->cpu_tenths_percent);
    App_FormatCompactSize(image_buffer, selected->module_size / 1024U);
    path_text = selected->exe_path[0] ? selected->exe_path : selected->exe_name;

    if (selected->has_memory_counters) {
        App_FormatCompactSize(working_set_buffer, selected->working_set_kb);
        App_FormatCompactSize(private_buffer, selected->private_kb);
        wsprintf(
            app->detail_text,
            TEXT("%s  |  PID %lu  Parent %lu  Threads %lu  Priority %ld\n")
            TEXT("Path: %s\n")
            TEXT("CPU %s%%  Working Set %s  Private %s  Image %s  Base 0x%08lX"),
            selected->exe_name,
            selected->process_id,
            selected->parent_process_id,
            selected->thread_count,
            selected->base_priority,
            path_text,
            cpu_buffer,
            working_set_buffer,
            private_buffer,
            image_buffer,
            selected->memory_base
        );
    } else {
        wsprintf(
            app->detail_text,
            TEXT("%s  |  PID %lu  Parent %lu  Threads %lu  Priority %ld\n")
            TEXT("Path: %s\n")
            TEXT("CPU %s%%  Working Set n/a  Private n/a  Image %s  Base 0x%08lX"),
            selected->exe_name,
            selected->process_id,
            selected->parent_process_id,
            selected->thread_count,
            selected->base_priority,
            path_text,
            cpu_buffer,
            image_buffer,
            selected->memory_base
        );
    }

    EnableWindow(app->end_task_button, selected->process_id != app->current_process_id);
    InvalidateRect(app->window, &app->footer_rect, FALSE);
}

static void App_AddColumn(HWND list, int index, int width, LPCTSTR title) {
    LVCOLUMN column;

    memset(&column, 0, sizeof(column));
    column.mask = LVCF_FMT | LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;
    column.fmt = LVCFMT_LEFT;
    column.cx = width;
    column.pszText = (LPTSTR)title;
    column.iSubItem = index;
    ListView_InsertColumn(list, index, &column);
}

static void App_CreateColumns(HWND list) {
    App_AddColumn(list, 0, 180, TEXT("Task"));
    App_AddColumn(list, 1, 50, TEXT("PID"));
    App_AddColumn(list, 2, 48, TEXT("CPU"));
    App_AddColumn(list, 3, 56, TEXT("WS"));
    App_AddColumn(list, 4, 56, TEXT("Priv"));
    App_AddColumn(list, 5, 52, TEXT("Image"));
}

static void App_ResizeColumns(APP_STATE* app, int width) {
    int task_width;
    int side_width;

    if (!app || !app->list) {
        return;
    }

    side_width = 50 + 48 + 56 + 56 + 52 + 18;
    task_width = width - side_width;
    if (task_width < 120) {
        task_width = 120;
    }

    ListView_SetColumnWidth(app->list, 0, task_width);
    ListView_SetColumnWidth(app->list, 1, 50);
    ListView_SetColumnWidth(app->list, 2, 48);
    ListView_SetColumnWidth(app->list, 3, 56);
    ListView_SetColumnWidth(app->list, 4, 56);
    ListView_SetColumnWidth(app->list, 5, 52);
}

static void App_SelectProcessById(APP_STATE* app, DWORD process_id) {
    int index;
    LVITEM item;

    if (!process_id) {
        return;
    }

    for (index = 0; index < ListView_GetItemCount(app->list); ++index) {
        memset(&item, 0, sizeof(item));
        item.mask = LVIF_PARAM | LVIF_STATE;
        item.iItem = index;

        if (ListView_GetItem(app->list, &item)) {
            if ((size_t)item.lParam < app->process_count) {
                if (app->processes[(size_t)item.lParam].process_id == process_id) {
                    ListView_SetItemState(app->list, index, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
                    ListView_EnsureVisible(app->list, index, FALSE);
                    return;
                }
            }
        }
    }
}

static void App_PopulateList(APP_STATE* app) {
    LVITEM item;
    WCHAR buffer[32];
    size_t index;

    ListView_DeleteAllItems(app->list);

    for (index = 0; index < app->process_count; ++index) {
        memset(&item, 0, sizeof(item));
        item.mask = LVIF_TEXT | LVIF_PARAM;
        item.iItem = (int)index;
        item.pszText = app->processes[index].exe_name;
        item.lParam = (LPARAM)index;
        ListView_InsertItem(app->list, &item);

        wsprintf(buffer, TEXT("%lu"), app->processes[index].process_id);
        ListView_SetItemText(app->list, (int)index, 1, buffer);

        App_FormatCpuTenths(buffer, app->processes[index].cpu_tenths_percent);
        ListView_SetItemText(app->list, (int)index, 2, buffer);

        if (app->processes[index].has_memory_counters) {
            App_FormatCompactSize(buffer, app->processes[index].working_set_kb);
        } else {
            lstrcpy(buffer, TEXT("n/a"));
        }
        ListView_SetItemText(app->list, (int)index, 3, buffer);

        if (app->processes[index].has_memory_counters) {
            App_FormatCompactSize(buffer, app->processes[index].private_kb);
        } else {
            lstrcpy(buffer, TEXT("n/a"));
        }
        ListView_SetItemText(app->list, (int)index, 4, buffer);

        if (app->processes[index].module_size != 0) {
            App_FormatCompactSize(buffer, app->processes[index].module_size / 1024U);
        } else {
            lstrcpy(buffer, TEXT("-"));
        }
        ListView_SetItemText(app->list, (int)index, 5, buffer);
    }
}

static void App_Refresh(APP_STATE* app, int preserve_selection) {
    PROCESS_RECORD* processes;
    size_t process_count;
    SYSTEM_METRICS metrics;
    DWORD selected_process_id;

    selected_process_id = 0;
    if (preserve_selection) {
        PROCESS_RECORD* selected;

        selected = App_GetSelectedProcess(app);
        if (selected) {
            selected_process_id = selected->process_id;
        }
    }

    if (!ProcessList_Refresh(&processes, &process_count, &metrics)) {
        App_SetStatus(app, TEXT("Refresh failed. Toolhelp snapshot or timing query could not be read."));
        return;
    }

    ProcessList_Free(app->processes);
    app->processes = processes;
    app->process_count = process_count;
    app->system_metrics = metrics;
    GetLocalTime(&app->last_refresh_time);
    app->has_refresh_time = 1;
    App_PushHistorySample(app, metrics.cpu_percent, metrics.memory_status.dwMemoryLoad);
    App_UpdateSummaryText(app);

    App_PopulateList(app);
    if (selected_process_id != 0) {
        App_SelectProcessById(app, selected_process_id);
    }

    App_SetStatus(app, TEXT("Sampled system CPU, memory history, and per-process CPU/memory statistics."));
    App_UpdateSelectionDetails(app);
    InvalidateRect(app->window, NULL, FALSE);
}

static void App_Layout(APP_STATE* app) {
    RECT client;
    int width;
    int height;
    int margin;
    int gap;
    int header_height;
    int card_height;
    int footer_height;
    int usable_width;
    int card_width;
    int content_top;
    int button_width;
    int button_height;
    int button_gap;
    int button_top;
    int footer_top;

    GetClientRect(app->window, &client);

    width = client.right - client.left;
    height = client.bottom - client.top;
    margin = 12;
    gap = 8;
    header_height = 54;
    card_height = 76;
    footer_height = 90;
    usable_width = width - (margin * 2);
    card_width = (usable_width - (gap * 2)) / 3;
    content_top = margin + header_height + gap + card_height + 12;
    footer_top = height - margin - footer_height;

    app->header_rect.left = margin;
    app->header_rect.top = margin;
    app->header_rect.right = width - margin;
    app->header_rect.bottom = margin + header_height;

    app->process_card_rect.left = margin;
    app->process_card_rect.top = app->header_rect.bottom + gap;
    app->process_card_rect.right = app->process_card_rect.left + card_width;
    app->process_card_rect.bottom = app->process_card_rect.top + card_height;

    app->cpu_card_rect.left = app->process_card_rect.right + gap;
    app->cpu_card_rect.top = app->process_card_rect.top;
    app->cpu_card_rect.right = app->cpu_card_rect.left + card_width;
    app->cpu_card_rect.bottom = app->process_card_rect.bottom;

    app->memory_card_rect.left = app->cpu_card_rect.right + gap;
    app->memory_card_rect.top = app->process_card_rect.top;
    app->memory_card_rect.right = width - margin;
    app->memory_card_rect.bottom = app->process_card_rect.bottom;

    app->footer_rect.left = margin;
    app->footer_rect.top = footer_top;
    app->footer_rect.right = width - margin;
    app->footer_rect.bottom = height - margin;

    app->compact_layout = (width < 520 || height < 340);
    button_width = app->compact_layout ? (usable_width - (gap * 2)) / 3 : 96;
    button_height = app->compact_layout ? 34 : 38;
    button_gap = gap;

    if (app->compact_layout) {
        button_top = footer_top - gap - button_height;

        app->list_rect.left = margin;
        app->list_rect.top = content_top;
        app->list_rect.right = width - margin;
        app->list_rect.bottom = button_top - gap;

        MoveWindow(app->refresh_button, margin, button_top, button_width, button_height, TRUE);
        MoveWindow(app->end_task_button, margin + button_width + gap, button_top, button_width, button_height, TRUE);
        MoveWindow(app->exit_button, margin + (button_width + gap) * 2, button_top, button_width, button_height, TRUE);
    } else {
        int rail_left;

        rail_left = width - margin - button_width;
        button_top = content_top;

        app->list_rect.left = margin;
        app->list_rect.top = content_top;
        app->list_rect.right = rail_left - gap;
        app->list_rect.bottom = footer_top - gap;

        MoveWindow(app->refresh_button, rail_left, button_top, button_width, button_height, TRUE);
        MoveWindow(app->end_task_button, rail_left, button_top + button_height + button_gap, button_width, button_height, TRUE);
        MoveWindow(app->exit_button, rail_left, button_top + (button_height + button_gap) * 2, button_width, button_height, TRUE);
    }

    if (app->list_rect.bottom < app->list_rect.top + 72) {
        app->list_rect.bottom = app->list_rect.top + 72;
    }

    MoveWindow(
        app->list,
        app->list_rect.left,
        app->list_rect.top,
        app->list_rect.right - app->list_rect.left,
        app->list_rect.bottom - app->list_rect.top,
        TRUE
    );

    App_ResizeColumns(app, app->list_rect.right - app->list_rect.left);
}

static void App_CreateControls(APP_STATE* app) {
    DWORD list_style;

    App_CreateFonts(app);

    list_style = WS_CHILD | WS_VISIBLE | WS_TABSTOP | LVS_REPORT | LVS_SHOWSELALWAYS | LVS_SINGLESEL;
#ifdef LVS_NOSORTHEADER
    list_style |= LVS_NOSORTHEADER;
#endif

    app->list = CreateWindowEx(
        WS_EX_CLIENTEDGE,
        WC_LISTVIEW,
        TEXT(""),
        list_style,
        0,
        0,
        0,
        0,
        app->window,
        (HMENU)IDC_LIST_PROCESSES,
        app->instance,
        NULL
    );

    app->refresh_button = CreateWindow(
        TEXT("BUTTON"),
        TEXT("Refresh"),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0,
        0,
        0,
        0,
        app->window,
        (HMENU)IDC_BUTTON_REFRESH,
        app->instance,
        NULL
    );

    app->end_task_button = CreateWindow(
        TEXT("BUTTON"),
        TEXT("End Task"),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0,
        0,
        0,
        0,
        app->window,
        (HMENU)IDC_BUTTON_ENDTASK,
        app->instance,
        NULL
    );

    app->exit_button = CreateWindow(
        TEXT("BUTTON"),
        TEXT("Close"),
        WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_OWNERDRAW,
        0,
        0,
        0,
        0,
        app->window,
        (HMENU)IDC_BUTTON_EXIT,
        app->instance,
        NULL
    );

    App_SetChildFont(app->list, app->body_font);
    App_SetChildFont(app->refresh_button, app->button_font);
    App_SetChildFont(app->end_task_button, app->button_font);
    App_SetChildFont(app->exit_button, app->button_font);

    ListView_SetExtendedListViewStyle(app->list, LVS_EX_FULLROWSELECT);
    ListView_SetBkColor(app->list, APP_COLOR_PANEL);
    ListView_SetTextBkColor(app->list, APP_COLOR_PANEL);
    ListView_SetTextColor(app->list, APP_COLOR_TEXT);
    App_CreateColumns(app->list);
    EnableWindow(app->end_task_button, FALSE);
}

static void App_DrawRoundedPanel(HDC hdc, const RECT* rect, COLORREF fill, COLORREF border, int radius) {
    HPEN pen;
    HBRUSH brush;
    HGDIOBJ old_pen;
    HGDIOBJ old_brush;

    pen = CreatePen(PS_SOLID, 1, border);
    brush = CreateSolidBrush(fill);
    old_pen = SelectObject(hdc, pen);
    old_brush = SelectObject(hdc, brush);

    RoundRect(hdc, rect->left, rect->top, rect->right, rect->bottom, radius, radius);

    SelectObject(hdc, old_pen);
    SelectObject(hdc, old_brush);
    DeleteObject(pen);
    DeleteObject(brush);
}

static void App_DrawHistoryGraph(HDC hdc, const RECT* rect, const DWORD* history, int count, int next, DWORD max_value, COLORREF line_color, COLORREF fill_color) {
    HBRUSH fill_brush;
    HPEN pen;
    HGDIOBJ old_pen;
    int index;
    int last_x;
    int last_y;

    fill_brush = CreateSolidBrush(fill_color);
    FillRect(hdc, rect, fill_brush);
    DeleteObject(fill_brush);

    pen = CreatePen(PS_SOLID, 1, line_color);
    old_pen = SelectObject(hdc, pen);

    MoveToEx(hdc, rect->left, rect->bottom - 1, NULL);
    LineTo(hdc, rect->right, rect->bottom - 1);

    if (count >= 2) {
        for (index = 0; index < count; ++index) {
            DWORD value;
            int x;
            int y;

            value = App_GetHistoryValue(history, count, next, index);
            if (value > max_value) {
                value = max_value;
            }

            if (count == 1) {
                x = rect->left;
            } else {
                x = rect->left + (index * (rect->right - rect->left - 1)) / (count - 1);
            }
            y = rect->bottom - 1 - (int)((value * (DWORD)(rect->bottom - rect->top - 2)) / max_value);

            if (index == 0) {
                MoveToEx(hdc, x, y, NULL);
            } else {
                MoveToEx(hdc, last_x, last_y, NULL);
                LineTo(hdc, x, y);
            }

            last_x = x;
            last_y = y;
        }
    }

    SelectObject(hdc, old_pen);
    DeleteObject(pen);
}

static void App_DrawMetricCard(
    HDC hdc,
    APP_STATE* app,
    const RECT* rect,
    LPCTSTR title,
    LPCTSTR value,
    LPCTSTR footer,
    COLORREF accent,
    const DWORD* history,
    int count,
    int next,
    COLORREF graph_fill
) {
    RECT stripe;
    RECT text_rect;
    RECT graph_rect;
    HBRUSH stripe_brush;
    HFONT old_font;
    int old_mode;
    COLORREF old_color;

    App_DrawRoundedPanel(hdc, rect, APP_COLOR_PANEL, APP_COLOR_BORDER, 10);

    stripe = *rect;
    stripe.bottom = stripe.top + 4;
    stripe.left += 1;
    stripe.right -= 1;
    stripe_brush = CreateSolidBrush(accent);
    FillRect(hdc, &stripe, stripe_brush);
    DeleteObject(stripe_brush);

    old_mode = SetBkMode(hdc, TRANSPARENT);

    text_rect = *rect;
    text_rect.left += 10;
    text_rect.right -= 10;
    text_rect.top += 8;
    text_rect.bottom = text_rect.top + 14;
    old_font = SelectObject(hdc, app->small_font);
    old_color = SetTextColor(hdc, APP_COLOR_MUTED);
    DrawText(hdc, title, -1, &text_rect, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

    text_rect = *rect;
    text_rect.left += 10;
    text_rect.right -= 10;
    text_rect.top += 22;
    text_rect.bottom = text_rect.top + 18;
    SelectObject(hdc, app->title_font);
    SetTextColor(hdc, APP_COLOR_TEXT);
    DrawText(hdc, value, -1, &text_rect, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

    if (history && count > 0) {
        graph_rect = *rect;
        graph_rect.left += 10;
        graph_rect.right -= 10;
        graph_rect.top = rect->bottom - 24;
        graph_rect.bottom = rect->bottom - 8;
        App_DrawHistoryGraph(hdc, &graph_rect, history, count, next, 100U, accent, graph_fill);
    } else {
        text_rect = *rect;
        text_rect.left += 10;
        text_rect.right -= 10;
        text_rect.top = rect->bottom - 22;
        text_rect.bottom = rect->bottom - 8;
        SelectObject(hdc, app->small_font);
        SetTextColor(hdc, APP_COLOR_MUTED);
        DrawText(hdc, footer, -1, &text_rect, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);
    }

    SetTextColor(hdc, old_color);
    SelectObject(hdc, old_font);
    SetBkMode(hdc, old_mode);
}

static void App_DrawHeader(HDC hdc, APP_STATE* app) {
    RECT title_rect;
    RECT subtitle_rect;
    HFONT old_font;
    int old_mode;
    COLORREF old_color;

    App_DrawRoundedPanel(hdc, &app->header_rect, APP_COLOR_ACCENT, APP_COLOR_ACCENT, 12);

    old_mode = SetBkMode(hdc, TRANSPARENT);
    old_font = SelectObject(hdc, app->title_font);
    old_color = SetTextColor(hdc, RGB(255, 255, 255));

    title_rect = app->header_rect;
    title_rect.left += 14;
    title_rect.right -= 14;
    title_rect.top += 8;
    title_rect.bottom = title_rect.top + 22;
    DrawText(hdc, APP_TITLE, -1, &title_rect, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

    subtitle_rect = app->header_rect;
    subtitle_rect.left += 14;
    subtitle_rect.right -= 14;
    subtitle_rect.top += 30;
    subtitle_rect.bottom -= 8;
    SelectObject(hdc, app->subtitle_font);
    SetTextColor(hdc, RGB(220, 241, 245));
    DrawText(hdc, APP_SUBTITLE, -1, &subtitle_rect, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

    SetTextColor(hdc, old_color);
    SelectObject(hdc, old_font);
    SetBkMode(hdc, old_mode);
}

static void App_DrawFooter(HDC hdc, APP_STATE* app) {
    RECT label_rect;
    RECT detail_rect;
    RECT status_rect;
    HFONT old_font;
    int old_mode;
    COLORREF old_color;

    App_DrawRoundedPanel(hdc, &app->footer_rect, APP_COLOR_PANEL_SOFT, APP_COLOR_BORDER, 10);

    old_mode = SetBkMode(hdc, TRANSPARENT);
    old_font = SelectObject(hdc, app->small_font);
    old_color = SetTextColor(hdc, APP_COLOR_MUTED);

    label_rect = app->footer_rect;
    label_rect.left += 10;
    label_rect.right -= 10;
    label_rect.top += 8;
    label_rect.bottom = label_rect.top + 12;
    DrawText(hdc, TEXT("Selection"), -1, &label_rect, DT_LEFT | DT_SINGLELINE | DT_VCENTER);

    detail_rect = app->footer_rect;
    detail_rect.left += 10;
    detail_rect.right -= 10;
    detail_rect.top += 22;
    detail_rect.bottom = detail_rect.top + 40;
    SelectObject(hdc, app->body_font);
    SetTextColor(hdc, APP_COLOR_TEXT);
    DrawText(hdc, app->detail_text, -1, &detail_rect, DT_LEFT | DT_WORDBREAK | DT_NOPREFIX);

    status_rect = app->footer_rect;
    status_rect.left += 10;
    status_rect.right -= 10;
    status_rect.top = app->footer_rect.bottom - 20;
    status_rect.bottom -= 8;
    SelectObject(hdc, app->small_font);
    SetTextColor(hdc, APP_COLOR_MUTED);
    DrawText(hdc, app->status_text, -1, &status_rect, DT_LEFT | DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS);

    SetTextColor(hdc, old_color);
    SelectObject(hdc, old_font);
    SetBkMode(hdc, old_mode);
}

static void App_Paint(APP_STATE* app, HDC hdc) {
    RECT client;
    HBRUSH background_brush;

    GetClientRect(app->window, &client);
    background_brush = CreateSolidBrush(APP_COLOR_BACKGROUND);
    FillRect(hdc, &client, background_brush);
    DeleteObject(background_brush);

    App_DrawHeader(hdc, app);
    App_DrawMetricCard(hdc, app, &app->process_card_rect, TEXT("Processes"), app->process_count_text, app->refresh_text, APP_COLOR_ACCENT, NULL, 0, 0, APP_COLOR_ACCENT_LIGHT);
    App_DrawMetricCard(hdc, app, &app->cpu_card_rect, TEXT("System CPU"), app->cpu_text, TEXT(""), APP_COLOR_CPU, app->cpu_history, app->history_count, app->history_next, APP_COLOR_CPU_LIGHT);
    App_DrawMetricCard(hdc, app, &app->memory_card_rect, TEXT("System Memory"), app->memory_text, TEXT(""), APP_COLOR_MEMORY, app->memory_history, app->history_count, app->history_next, APP_COLOR_MEMORY_LIGHT);
    App_DrawFooter(hdc, app);
}

static LPCTSTR App_ButtonTextFromId(UINT control_id) {
    switch (control_id) {
        case IDC_BUTTON_REFRESH:
            return TEXT("Refresh");
        case IDC_BUTTON_ENDTASK:
            return TEXT("End Task");
        case IDC_BUTTON_EXIT:
            return TEXT("Close");
    }
    return TEXT("");
}

static void App_ButtonColors(UINT control_id, COLORREF* fill, COLORREF* border) {
    switch (control_id) {
        case IDC_BUTTON_REFRESH:
            *fill = APP_COLOR_ACCENT;
            *border = RGB(23, 97, 111);
            break;
        case IDC_BUTTON_ENDTASK:
            *fill = APP_COLOR_DANGER;
            *border = APP_COLOR_DANGER_DARK;
            break;
        default:
            *fill = APP_COLOR_BUTTON_NEUTRAL;
            *border = APP_COLOR_BUTTON_NEUTRAL_DARK;
            break;
    }
}

static void App_DrawButton(APP_STATE* app, const DRAWITEMSTRUCT* draw_item) {
    RECT rect;
    COLORREF fill;
    COLORREF border;
    COLORREF text_color;
    HPEN pen;
    HBRUSH brush;
    HGDIOBJ old_pen;
    HGDIOBJ old_brush;
    HFONT old_font;
    int old_mode;
    COLORREF old_color;

    rect = draw_item->rcItem;
    App_ButtonColors(draw_item->CtlID, &fill, &border);

    if (draw_item->itemState & ODS_DISABLED) {
        fill = RGB(188, 196, 201);
        border = RGB(164, 173, 179);
        text_color = RGB(114, 122, 128);
    } else {
        text_color = RGB(255, 255, 255);
        if (draw_item->itemState & ODS_SELECTED) {
            fill = RGB(
                (GetRValue(fill) * 9) / 10,
                (GetGValue(fill) * 9) / 10,
                (GetBValue(fill) * 9) / 10
            );
        }
    }

    pen = CreatePen(PS_SOLID, 1, border);
    brush = CreateSolidBrush(fill);
    old_pen = SelectObject(draw_item->hDC, pen);
    old_brush = SelectObject(draw_item->hDC, brush);

    RoundRect(draw_item->hDC, rect.left, rect.top, rect.right, rect.bottom, 10, 10);

    SelectObject(draw_item->hDC, old_pen);
    SelectObject(draw_item->hDC, old_brush);
    DeleteObject(pen);
    DeleteObject(brush);

    old_font = SelectObject(draw_item->hDC, app->button_font);
    old_mode = SetBkMode(draw_item->hDC, TRANSPARENT);
    old_color = SetTextColor(draw_item->hDC, text_color);

    if (draw_item->itemState & ODS_SELECTED) {
        OffsetRect(&rect, 0, 1);
    }

    DrawText(
        draw_item->hDC,
        App_ButtonTextFromId(draw_item->CtlID),
        -1,
        &rect,
        DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_END_ELLIPSIS
    );

    SetTextColor(draw_item->hDC, old_color);
    SetBkMode(draw_item->hDC, old_mode);
    SelectObject(draw_item->hDC, old_font);
}

static LRESULT App_HandleListCustomDraw(const APP_STATE* app, LPNMLVCUSTOMDRAW draw) {
    if (draw->nmcd.dwDrawStage == CDDS_PREPAINT) {
        return CDRF_NOTIFYITEMDRAW;
    }

    if (draw->nmcd.dwDrawStage == CDDS_ITEMPREPAINT) {
        if (draw->nmcd.uItemState & CDIS_SELECTED) {
            draw->clrTextBk = APP_COLOR_ACCENT_LIGHT;
            draw->clrText = APP_COLOR_TEXT;
        } else if ((draw->nmcd.dwItemSpec % 2) != 0) {
            draw->clrTextBk = APP_COLOR_PANEL_SOFT;
            draw->clrText = APP_COLOR_TEXT;
        } else {
            draw->clrTextBk = APP_COLOR_PANEL;
            draw->clrText = APP_COLOR_TEXT;
        }
        return CDRF_DODEFAULT;
    }

    return CDRF_DODEFAULT;
}

static APP_STATE* App_GetState(HWND window) {
    return (APP_STATE*)GetWindowLongPtr(window, GWLP_USERDATA);
}

static LRESULT CALLBACK App_WindowProc(HWND window, UINT message, WPARAM w_param, LPARAM l_param) {
    APP_STATE* app;

    app = App_GetState(window);

    switch (message) {
        case WM_CREATE:
        {
            app = (APP_STATE*)((CREATESTRUCT*)l_param)->lpCreateParams;
            app->window = window;
            app->current_process_id = GetCurrentProcessId();
            lstrcpy(app->process_count_text, TEXT("0 active"));
            lstrcpy(app->cpu_text, TEXT("Sampling"));
            lstrcpy(app->memory_text, TEXT("0% load"));
            lstrcpy(app->refresh_text, TEXT("Waiting"));
            lstrcpy(app->detail_text, TEXT("Select a process to inspect sampled CPU, memory, and module details."));
            lstrcpy(app->status_text, TEXT("Starting process monitor..."));

            SetWindowLongPtr(window, GWLP_USERDATA, (LONG_PTR)app);
            App_LoadWindowIcons(app);
            App_CreateControls(app);
            App_Layout(app);
            App_Refresh(app, FALSE);
            SetTimer(window, IDT_AUTO_REFRESH, AUTO_REFRESH_MS, NULL);
            return 0;
        }

        case WM_SIZE:
            if (app) {
                App_Layout(app);
                InvalidateRect(window, NULL, FALSE);
            }
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_PAINT:
            if (app) {
                PAINTSTRUCT paint;
                BeginPaint(window, &paint);
                App_Paint(app, paint.hdc);
                EndPaint(window, &paint);
                return 0;
            }
            break;

        case WM_DRAWITEM:
            if (app) {
                App_DrawButton(app, (const DRAWITEMSTRUCT*)l_param);
                return TRUE;
            }
            return FALSE;

        case WM_COMMAND:
            if (!app) {
                return 0;
            }

            switch (LOWORD(w_param)) {
                case IDC_BUTTON_REFRESH:
                    App_Refresh(app, TRUE);
                    return 0;

                case IDC_BUTTON_ENDTASK:
                {
                    PROCESS_RECORD* selected;

                    selected = App_GetSelectedProcess(app);
                    if (!selected) {
                        return 0;
                    }

                    if (MessageBox(
                            window,
                            TEXT("Terminate the selected process?"),
                            APP_TITLE,
                            MB_YESNO | MB_ICONQUESTION
                        ) == IDYES) {
                        if (!ProcessList_Terminate(selected->process_id, app->current_process_id)) {
                            MessageBox(window, TEXT("The selected process could not be terminated."), APP_TITLE, MB_OK | MB_ICONEXCLAMATION);
                            App_SetStatus(app, TEXT("Terminate failed. The target may be protected or already exiting."));
                        } else {
                            App_SetStatus(app, TEXT("Terminate request sent. Refreshing process list."));
                        }
                        App_Refresh(app, FALSE);
                    }
                    return 0;
                }

                case IDC_BUTTON_EXIT:
                    DestroyWindow(window);
                    return 0;
            }
            return 0;

        case WM_SYSKEYDOWN:
            if (w_param == VK_F4) {
                DestroyWindow(window);
                return 0;
            }
            break;

        case WM_NOTIFY:
            if (!app) {
                return 0;
            }

            if (((LPNMHDR)l_param)->idFrom == IDC_LIST_PROCESSES) {
                if (((LPNMHDR)l_param)->code == LVN_ITEMCHANGED) {
                    App_UpdateSelectionDetails(app);
                    return 0;
                }

                if ((int)((LPNMHDR)l_param)->code == NM_CUSTOMDRAW) {
                    return App_HandleListCustomDraw(app, (LPNMLVCUSTOMDRAW)l_param);
                }
            }
            return 0;

        case WM_TIMER:
            if (app && w_param == IDT_AUTO_REFRESH) {
                App_Refresh(app, TRUE);
            }
            return 0;

        case WM_DESTROY:
            if (app) {
                KillTimer(window, IDT_AUTO_REFRESH);
                ProcessList_Free(app->processes);
                app->processes = NULL;
                app->process_count = 0;
                App_DestroyWindowIcons(app);
                App_DestroyFonts(app);
            }
            PostQuitMessage(0);
            return 0;
    }

    return DefWindowProc(window, message, w_param, l_param);
}

static int App_RegisterClass(HINSTANCE instance) {
    WNDCLASS window_class;

    memset(&window_class, 0, sizeof(window_class));
    window_class.style = CS_HREDRAW | CS_VREDRAW;
    window_class.lpfnWndProc = App_WindowProc;
    window_class.hInstance = instance;
    window_class.hIcon = LoadIcon(instance, MAKEINTRESOURCE(IDI_APPICON));
    window_class.hCursor = LoadCursor(NULL, IDC_ARROW);
    window_class.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    window_class.lpszClassName = APP_CLASS_NAME;

    return RegisterClass(&window_class) != 0;
}

int WINAPI WinMain(HINSTANCE instance, HINSTANCE previous_instance, LPWSTR command_line, int show_command) {
    INITCOMMONCONTROLSEX controls;
    APP_STATE app;
    HWND window;
    MSG message;

    memset(&controls, 0, sizeof(controls));
    controls.dwSize = sizeof(controls);
    controls.dwICC = ICC_LISTVIEW_CLASSES;
    InitCommonControlsEx(&controls);

    if (!App_RegisterClass(instance)) {
        MessageBox(NULL, TEXT("Window class registration failed."), APP_TITLE, MB_OK | MB_ICONERROR);
        return 1;
    }

    memset(&app, 0, sizeof(app));
    app.instance = instance;

    window = CreateWindow(
        APP_CLASS_NAME,
        APP_TITLE,
        WS_VISIBLE | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX,
        CW_USEDEFAULT,
        CW_USEDEFAULT,
        620,
        350,
        NULL,
        NULL,
        instance,
        &app
    );

    if (!window) {
        MessageBox(NULL, TEXT("Main window creation failed."), APP_TITLE, MB_OK | MB_ICONERROR);
        return 1;
    }

    ShowWindow(window, show_command);
    UpdateWindow(window);

    while (GetMessage(&message, NULL, 0, 0)) {
        TranslateMessage(&message);
        DispatchMessage(&message);
    }

    return (int)message.wParam;
}
