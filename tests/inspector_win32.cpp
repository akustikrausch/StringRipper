// Standalone MSVC test. Construct only the hidden inspector, no app startup.
#include "../src/main.cpp"

#ifdef SR_FILES_ONLY
static LRESULT CALLBACK fileTestProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    return msg == WM_COPYDATA || msg == WM_DROPFILES ? WndProc(hwnd, msg, wp, lp) : InspectorProc(hwnd, msg, wp, lp);
}
#endif

int main() {
    if (!LoadLibraryW(L"Msftedit.dll")) return 1;
    g_fontMono = (HFONT)GetStockObject(ANSI_FIXED_FONT);
    g_font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
    g_ins.file = true;
    g_ins.start = 4096;
    g_ins.hit = 4112;
    g_ins.bytes.assign(17, 'A');
    g_ins.bytes[1] = 13;
    g_ins.bytes[15] = 0x93;
    g_ins.bytes[16] = 0xc1;
    // Exercise the file access and export helpers used by the GUI.
    namespace fs = std::filesystem;
    const auto folder = fs::temp_directory_path() /
        (std::wstring(L"\u00c4rger \u97f3\u697d-") + std::to_wstring(GetCurrentProcessId()));
    if (!fs::create_directory(folder)) return 14;
    g_ins.path = folder / L"\u00d6 \u66f2.txt";
    std::string fixture(4096, '-');
    fixture.append(reinterpret_cast<const char*>(g_ins.bytes.data()), g_ins.bytes.size());
    const bool saved = writeTextFile(g_ins.path.wstring(), fixture);
    std::vector<uint8_t> read(17);
    const auto got = inspectRead(4096, read.data(), read.size());
    fs::remove(g_ins.path);
    fs::remove(folder);
    if (!saved || got != read.size() || read != g_ins.bytes) return 15;
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
#ifdef SR_FILES_ONLY
    wc.lpfnWndProc = fileTestProc;
#else
    wc.lpfnWndProc = InspectorProc;
#endif
    wc.lpszClassName = L"LocalInspectorTest";
    if (!RegisterClassW(&wc)) return 2;
    HWND h = CreateWindowW(wc.lpszClassName, L"", WS_POPUP, 0, 0, 1100, 600,
                           nullptr, nullptr, wc.hInstance, nullptr);
    if (!h) return 3;
    g_inspector = h;
    inspectRender(0);
    auto combo = GetDlgItem(h, IN_CHARSET);
    if (!combo) return 4;
    for (int mode : {0, 1, 2, 0}) {
        SendMessageW(combo, CB_SETCURSEL, mode, 0);
        SendMessageW(h, WM_COMMAND, MAKEWPARAM(IN_CHARSET, CBN_SELCHANGE), (LPARAM)combo);
        for (auto pane : g_insPane) {
            if (!(GetWindowLongW(pane, GWL_STYLE) & ES_READONLY)) return 5;
            if (SendMessageW(pane, EM_GETLINECOUNT, 0, 0) != 2) return 6;
        }
        if (!controlText(g_insPane[0]).ends_with(L"000000001010")) return 7;
        if (!controlText(g_insPane[1]).ends_with(L"C1")) return 8;
        auto text = controlText(g_insPane[2]);
        if (!text.starts_with(L"A.")) return 9;
        if (!mode && !text.ends_with(L".")) return 10;
        if (mode && (text.at(19) != L'\u00b7' || text.at(33) != L'\u00b7')) return 11;
        if (mode && text.back() != (mode == 1 ? L'\u2660' : L'A')) return 12;
        CHARRANGE sel{};
        SendMessageW(g_insPane[2], EM_EXGETSEL, 0, (LPARAM)&sel);
        if (sel.cpMin != (mode ? 53 : 17)) return 13;
    }
#ifdef SR_FILES_ONLY
    const std::vector<fs::path> paths{g_ins.path, folder};
    if (forwardPaths(h, {L"relative.txt"})) return 16;
    g_scanning = true;
    if (forwardPaths(h, paths)) return 17;
    g_scanning = false;
    EnableWindow(h, FALSE);
    if (forwardPaths(h, paths)) return 18;
    EnableWindow(h, TRUE);
    if (!forwardPaths(h, paths) || g_autoRipPaths != paths || forwardPaths(h, paths)) return 19;
    MSG pending{};
    if (!PeekMessageW(&pending, h, WM_APP_SCAN_FILES, WM_APP_SCAN_FILES, PM_REMOVE)) return 20;
    if (PeekMessageW(&pending, h, WM_APP_SCAN_FILES, WM_APP_SCAN_FILES, PM_REMOVE)) return 21;
    g_autoRipPaths.clear();
    g_source = CreateWindowW(L"STATIC", L"", WS_CHILD, 0, 0, 0, 0, h, nullptr, wc.hInstance, nullptr);
    g_search = g_scan = g_status = CreateWindowW(L"STATIC", L"", WS_CHILD, 0, 0, 0, 0, h, nullptr, wc.hInstance, nullptr);
    if (!g_source || !g_scan) return 22;
    std::wstring names;
    for (const auto& path : paths) { names += path.wstring(); names += L'\0'; }
    names += L'\0';
    auto block = GlobalAlloc(GHND, sizeof(DROPFILES) + names.size() * sizeof(wchar_t));
    if (!block) return 23;
    auto drop = static_cast<DROPFILES*>(GlobalLock(block));
    if (!drop) return 24;
    drop->pFiles = sizeof(DROPFILES);
    drop->fWide = TRUE;
    std::copy(names.begin(), names.end(), reinterpret_cast<wchar_t*>(drop + 1));
    GlobalUnlock(block);
    SendMessageW(h, WM_DROPFILES, (WPARAM)block, 0);
    if (g_chosenPaths != paths || controlText(g_source) != L"2 paths: " + paths[0].wstring()) return 25;
#endif
    DestroyWindow(h);
    return 0;
}
