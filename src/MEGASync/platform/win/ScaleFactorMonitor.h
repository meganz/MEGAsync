#ifndef SCALE_FACTOR_MONITOR_H
#define SCALE_FACTOR_MONITOR_H

#include <windows.h>

namespace ScaleFactorMonitor
{
// Zero means unavailable; callers choose whether to skip compensation or use a default DPI.
inline UINT effectiveDpi(HMONITOR monitor)
{
    using GetDpiForMonitorFn = HRESULT(WINAPI*)(HMONITOR, int, UINT*, UINT*);
    static const auto getDpiForMonitor = []()
    {
        const auto module = LoadLibraryW(L"shcore.dll");
        return module ? reinterpret_cast<GetDpiForMonitorFn>(
                            GetProcAddress(module, "GetDpiForMonitor")) :
                        nullptr;
    }();
    UINT dpiX = 0;
    UINT dpiY = 0;
    if (getDpiForMonitor && monitor &&
        SUCCEEDED(getDpiForMonitor(monitor, 0 /*MDT_EFFECTIVE_DPI*/, &dpiX, &dpiY)))
    {
        return dpiX;
    }
    return 0;
}

inline HMONITOR cursorMonitor()
{
    POINT cursor{};
    return GetCursorPos(&cursor) ? MonitorFromPoint(cursor, MONITOR_DEFAULTTONEAREST) : nullptr;
}

// Windows messages can name the destination DPI before the window is mostly on that
// monitor. Query Windows' current DPI, independently of Qt's delayed screen updates.
// Queries are supplied separately so the message-time selection policy can be tested.
// If a keyboard move has several possible destinations at that DPI and the cursor is
// elsewhere, return no monitor: Qt's default size may then be wrong with reduced factors.
template<typename CursorQuery, typename DpiQuery, typename MonitorQuery>
HMONITOR resolve(HMONITOR windowMonitor,
                 UINT dpi,
                 CursorQuery monitorUnderCursor,
                 DpiQuery dpiForMonitor,
                 MonitorQuery allMonitors)
{
    if (!dpi)
    {
        return nullptr;
    }
    if (windowMonitor && dpiForMonitor(windowMonitor) == dpi)
    {
        return windowMonitor;
    }
    const auto cursor = monitorUnderCursor();
    if (cursor && dpiForMonitor(cursor) == dpi)
    {
        return cursor;
    }

    HMONITOR match = nullptr;
    for (auto monitor: allMonitors())
    {
        const auto monitorDpi = dpiForMonitor(monitor);
        if (!monitorDpi)
        {
            // A failed query prevents establishing a unique match.
            return nullptr;
        }
        if (monitorDpi == dpi)
        {
            if (match)
            {
                // DPI alone cannot identify a monitor when several match.
                return nullptr;
            }
            match = monitor;
        }
    }
    return match;
}
}

#endif
