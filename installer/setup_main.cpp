#include <windows.h>
#include <commctrl.h>
#include <dwmapi.h>
#include <objbase.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace {

constexpr int kResPayloadId = 101;
constexpr UINT WM_INSTALL_PROGRESS = WM_APP + 1;
constexpr UINT WM_INSTALL_DONE = WM_APP + 2;

constexpr int ID_EDIT_DIR = 1001;
constexpr int ID_BTN_BROWSE = 1002;
constexpr int ID_CHK_DESKTOP = 1003;
constexpr int ID_CHK_STARTMENU = 1004;
constexpr int ID_BTN_INSTALL = 1005;
constexpr int ID_BTN_LAUNCH = 1006;
constexpr int ID_BTN_CLOSE = 1007;

// Dawn Paper Palette matching InkDesk Qt6 UI spec
constexpr COLORREF kBgCanvas = RGB(0xF5, 0xF2, 0xEB);
constexpr COLORREF kBgSurface = RGB(0xFC, 0xFB, 0xF8);
constexpr COLORREF kBgSunken = RGB(0xEC, 0xE7, 0xDC);
constexpr COLORREF kInkPrimary = RGB(0x24, 0x21, 0x1D);
constexpr COLORREF kInkSecondary = RGB(0x6B, 0x65, 0x5B);
constexpr COLORREF kHairline = RGB(0xDD, 0xD6, 0xCA);
constexpr COLORREF kAccent = RGB(0x9E, 0x5B, 0x3B);
constexpr COLORREF kAccentHover = RGB(0x86, 0x4A, 0x2E);
constexpr COLORREF kSage = RGB(0x4E, 0x6E, 0x5D);

struct InstallerState {
    HWND hwnd = nullptr;
    HWND editDir = nullptr;
    HWND btnBrowse = nullptr;
    HWND chkDesktop = nullptr;
    HWND chkStartMenu = nullptr;
    HWND btnInstall = nullptr;
    HWND btnLaunch = nullptr;
    HWND btnClose = nullptr;

    HFONT fontTitle = nullptr;
    HFONT fontSub = nullptr;
    HFONT fontUi = nullptr;
    HFONT fontBold = nullptr;
    HBRUSH brCanvas = nullptr;
    HBRUSH brSurface = nullptr;

    std::wstring installDir = L"C:\\Program Files\\InkDesk";
    std::wstring statusText = L"准备安装 InkDesk（墨纸书台）v1.0.0 — KPW6 书库与无损转码桌面端";
    int progress = 0;
    std::atomic<bool> installing{false};
    bool finished = false;
    bool ok = false;
    bool desktopShortcut = true;
    bool startMenuShortcut = true;

    // Joinable worker handle; joined in WM_CLOSE / WM_DESTROY so no detached
    // thread can outlive the window or leak PostMessage'd std::wstring payloads.
    std::thread worker;
    std::mutex workerMutex;

    void joinWorker() {
        std::lock_guard<std::mutex> lock(workerMutex);
        if (worker.joinable()) {
            worker.join();
        }
    }
};

InstallerState g_state;

std::wstring getSelfExePath() {
    wchar_t buf[MAX_PATH]{};
    const DWORD len = GetModuleFileNameW(nullptr, buf, MAX_PATH);
    if (len == 0) return {};
    if (len >= MAX_PATH) {
        // Truncated (or exactly full) buffer: retry with a heap buffer sized from the error.
        const DWORD needed = GetModuleFileNameW(nullptr, nullptr, 0);
        if (needed == 0) return {};
        std::wstring big(static_cast<size_t>(needed) + 1, L'\0');
        const DWORD len2 = GetModuleFileNameW(nullptr, big.data(), static_cast<DWORD>(big.size()));
        if (len2 == 0 || len2 >= big.size()) return {};
        big.resize(len2);
        return big;
    }
    if (len < MAX_PATH) buf[len] = L'\0';
    return std::wstring(buf, len);
}

std::wstring getKnownFolder(REFKNOWNFOLDERID id) {
    PWSTR p = nullptr;
    std::wstring out;
    if (SUCCEEDED(SHGetKnownFolderPath(id, 0, nullptr, &p)) && p) {
        out = p;
        CoTaskMemFree(p);
    }
    return out;
}

bool createShortcut(const std::wstring& lnkPath,
                    const std::wstring& targetExe,
                    const std::wstring& args,
                    const std::wstring& workDir,
                    const std::wstring& description) {
    std::wstring parent = lnkPath;
    PathRemoveFileSpecW(parent.data());
    SHCreateDirectoryExW(nullptr, parent.c_str(), nullptr);

    IShellLinkW* psl = nullptr;
    if (FAILED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void**>(&psl)))) {
        return false;
    }
    psl->SetPath(targetExe.c_str());
    if (!args.empty()) psl->SetArguments(args.c_str());
    if (!workDir.empty()) psl->SetWorkingDirectory(workDir.c_str());
    if (!description.empty()) psl->SetDescription(description.c_str());
    psl->SetIconLocation(targetExe.c_str(), 0);

    IPersistFile* ppf = nullptr;
    bool ok = false;
    if (SUCCEEDED(psl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&ppf)))) {
        ok = SUCCEEDED(ppf->Save(lnkPath.c_str(), TRUE));
        ppf->Release();
    }
    psl->Release();
    return ok;
}

bool runHiddenProcess(const std::wstring& cmdLine, DWORD timeoutMs = 180000) {
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::wstring mutableCmd = cmdLine;
    if (!CreateProcessW(nullptr, mutableCmd.data(), nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        return false;
    }
    const DWORD wait = WaitForSingleObject(pi.hProcess, timeoutMs);
    DWORD exitCode = 1;
    if (wait == WAIT_OBJECT_0) {
        GetExitCodeProcess(pi.hProcess, &exitCode);
    } else {
        TerminateProcess(pi.hProcess, 1);
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return exitCode == 0;
}

bool extractPayloadZip(const std::wstring& outZipPath, std::wstring& errOut) {
    HRSRC hRes = FindResourceW(nullptr, MAKEINTRESOURCEW(kResPayloadId), RT_RCDATA);
    if (!hRes) {
        errOut = L"安装包内未嵌入载荷资源 (RCDATA 101)";
        return false;
    }
    HGLOBAL hMem = LoadResource(nullptr, hRes);
    const DWORD sz = SizeofResource(nullptr, hRes);
    const void* ptr = LockResource(hMem);
    if (!ptr || sz == 0) {
        errOut = L"读取安装包载荷失败";
        return false;
    }
    HANDLE hf = CreateFileW(outZipPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (hf == INVALID_HANDLE_VALUE) {
        errOut = L"无法创建临时释放文件";
        return false;
    }
    DWORD written = 0;
    const BOOL ok = WriteFile(hf, ptr, sz, &written, nullptr);
    CloseHandle(hf);
    if (!ok || written != sz) {
        errOut = L"写入临时压缩包失败";
        return false;
    }
    return true;
}

DWORD calcDirSizeKB(const std::wstring& dir) {
    ULONGLONG total = 0;
    std::vector<std::wstring> stack = {dir};
    while (!stack.empty()) {
        std::wstring cur = stack.back();
        stack.pop_back();
        WIN32_FIND_DATAW fd{};
        HANDLE h = FindFirstFileW((cur + L"\\*").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE) continue;
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            std::wstring full = cur + L"\\" + fd.cFileName;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                stack.push_back(full);
            } else {
                ULARGE_INTEGER li;
                li.LowPart = fd.nFileSizeLow;
                li.HighPart = fd.nFileSizeHigh;
                total += li.QuadPart;
            }
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return static_cast<DWORD>(total / 1024ULL);
}

bool writeUninstallRegistry(const std::wstring& installDir) {
    HKEY hKey = nullptr;
    const wchar_t* subKey = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\InkDesk";
    if (RegCreateKeyExW(HKEY_CURRENT_USER, subKey, 0, nullptr, 0, KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    auto setStr = [&](const wchar_t* name, const std::wstring& val) {
        RegSetValueExW(hKey, name, 0, REG_SZ,
                       reinterpret_cast<const BYTE*>(val.c_str()),
                       static_cast<DWORD>((val.size() + 1) * sizeof(wchar_t)));
    };
    auto setDword = [&](const wchar_t* name, DWORD val) {
        RegSetValueExW(hKey, name, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&val), sizeof(val));
    };

    const std::wstring mainExe = installDir + L"\\InkDesk.exe";
    const std::wstring uninstCmd = L"\"" + installDir + L"\\Uninstall.exe\" --uninstall";
    setStr(L"DisplayName", L"InkDesk 墨纸书台 (KPW6)");
    setStr(L"DisplayVersion", L"1.0.0");
    setStr(L"Publisher", L"Starrim");
    setStr(L"InstallLocation", installDir);
    setStr(L"DisplayIcon", mainExe + L",0");
    setStr(L"UninstallString", uninstCmd);
    setStr(L"QuietUninstallString", uninstCmd + L" --silent");
    setDword(L"EstimatedSize", calcDirSizeKB(installDir));
    setDword(L"NoModify", 1);
    setDword(L"NoRepair", 1);
    RegCloseKey(hKey);
    return true;
}

std::wstring escapePowerShellSingleQuotes(const std::wstring& in) {
    std::wstring out;
    out.reserve(in.size() + 8);
    for (wchar_t c : in) {
        if (c == L'\'') {
            out += L"''";
        } else {
            out += c;
        }
    }
    return out;
}

bool performInstall(const std::wstring& installDir,
                    bool mkDesktop,
                    bool mkStartMenu,
                    const std::function<void(int, const std::wstring&)>& onProg,
                    std::wstring& errOut) {
    const HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool comInited = SUCCEEDED(hrCom);
    auto report = [&](int p, const std::wstring& s) {
        if (onProg) onProg(p, s);
    };

    report(10, L"创建目标安装目录...");
    const int dirRc = SHCreateDirectoryExW(nullptr, installDir.c_str(), nullptr);
    if (dirRc != ERROR_SUCCESS && dirRc != ERROR_ALREADY_EXISTS && dirRc != ERROR_FILE_EXISTS) {
        errOut = L"无法创建安装目录：" + installDir;
        if (comInited) CoUninitialize();
        return false;
    }

    report(25, L"释放内置软件包载荷...");
    wchar_t tmpDir[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tmpDir);
    const std::wstring zipPath = std::wstring(tmpDir) + L"InkDesk_Payload_Setup.zip";
    if (!extractPayloadZip(zipPath, errOut)) {
        if (comInited) CoUninitialize();
        return false;
    }

    report(50, L"展开 InkDesk 与 Qt6 运行时...");
    const std::wstring tarCmd = L"tar.exe -xf \"" + zipPath + L"\" -C \"" + installDir + L"\"";
    if (!runHiddenProcess(tarCmd, 240000)) {
        // Fallback to PowerShell Expand-Archive. Single-quoted paths must have their
        // embedded single quotes doubled or PowerShell breaks out of the literal.
        const std::wstring psZip = escapePowerShellSingleQuotes(zipPath);
        const std::wstring psDest = escapePowerShellSingleQuotes(installDir);
        const std::wstring psCmd =
            L"powershell.exe -NoProfile -ExecutionPolicy Bypass -Command \"Expand-Archive -LiteralPath '" +
            psZip + L"' -DestinationPath '" + psDest + L"' -Force\"";
        if (!runHiddenProcess(psCmd, 240000)) {
            DeleteFileW(zipPath.c_str());
            errOut = L"解压安装包失败，请检查目录写权限";
            if (comInited) CoUninitialize();
            return false;
        }
    }
    DeleteFileW(zipPath.c_str());

    const std::wstring mainExe = installDir + L"\\InkDesk.exe";
    if (!PathFileExistsW(mainExe.c_str())) {
        errOut = L"解压后未找到 InkDesk.exe，安装未完成";
        if (comInited) CoUninitialize();
        return false;
    }

    report(80, L"写入标准卸载程序与系统注册表...");
    const std::wstring uninstExe = installDir + L"\\Uninstall.exe";
    const std::wstring selfExe = getSelfExePath();
    if (!selfExe.empty() && _wcsicmp(selfExe.c_str(), uninstExe.c_str()) != 0) {
        CopyFileW(selfExe.c_str(), uninstExe.c_str(), FALSE);
    }
    writeUninstallRegistry(installDir);

    report(92, L"创建快捷方式...");
    if (mkDesktop) {
        const std::wstring desk = getKnownFolder(FOLDERID_Desktop);
        if (!desk.empty()) {
            createShortcut(desk + L"\\InkDesk 墨纸书台.lnk", mainExe, L"", installDir,
                           L"InkDesk 墨纸书台 — KPW6 书籍管理与无损转码桌面端");
        }
    }
    if (mkStartMenu) {
        const std::wstring programs = getKnownFolder(FOLDERID_Programs);
        if (!programs.empty()) {
            const std::wstring folder = programs + L"\\InkDesk";
            createShortcut(folder + L"\\InkDesk 墨纸书台.lnk", mainExe, L"", installDir,
                           L"InkDesk 墨纸书台 — KPW6 书籍管理与无损转码桌面端");
            createShortcut(folder + L"\\卸载 InkDesk.lnk", uninstExe, L"--uninstall", installDir,
                           L"卸载 InkDesk 墨纸书台");
        }
    }

    report(100, L"安装完成！可随时从桌面或开始菜单启动 InkDesk。");
    if (comInited) CoUninitialize();
    return true;
}

int performUninstall(bool silent) {
    const HRESULT hrCom = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const bool comInited = SUCCEEDED(hrCom);
    std::wstring installDir = getSelfExePath();
    if (installDir.empty()) {
        if (!silent) MessageBoxW(nullptr, L"无法定位卸载程序路径，卸载中止。", L"卸载失败", MB_OK | MB_ICONERROR);
        if (comInited) CoUninitialize();
        return 1;
    }
    PathRemoveFileSpecW(installDir.data());
    installDir.resize(wcslen(installDir.c_str()));

    if (!silent) {
        const std::wstring msg = L"确定要卸载 InkDesk 墨纸书台吗？\n\n将移除软件目录：\n" + installDir +
                                 L"\n（不会删除您的 Calibre 书库与原书籍文件）";
        if (MessageBoxW(nullptr, msg.c_str(), L"卸载 InkDesk 墨纸书台", MB_YESNO | MB_ICONQUESTION) != IDYES) {
            if (comInited) CoUninitialize();
            return 0;
        }
    }

    // Remove shortcuts
    const std::wstring desk = getKnownFolder(FOLDERID_Desktop);
    if (!desk.empty()) DeleteFileW((desk + L"\\InkDesk 墨纸书台.lnk").c_str());

    const std::wstring programs = getKnownFolder(FOLDERID_Programs);
    if (!programs.empty()) {
        const std::wstring folder = programs + L"\\InkDesk";
        DeleteFileW((folder + L"\\InkDesk 墨纸书台.lnk").c_str());
        DeleteFileW((folder + L"\\卸载 InkDesk.lnk").c_str());
        RemoveDirectoryW(folder.c_str());
    }

    // Remove uninstall registry key
    RegDeleteKeyW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\InkDesk");

    // Schedule self-removal of install directory after exit
    const std::wstring cmd = L"cmd.exe /c ping -n 2 127.0.0.1 >nul & rmdir /s /q \"" + installDir + L"\"";
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION pi{};
    std::wstring mut = cmd;
    if (CreateProcessW(nullptr, mut.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi)) {
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
    }

    if (!silent) {
        MessageBoxW(nullptr, L"InkDesk 墨纸书台已卸载完成。", L"卸载完成", MB_OK | MB_ICONINFORMATION);
    }
    if (comInited) CoUninitialize();
    return 0;
}

void drawOwnerButton(const DRAWITEMSTRUCT* dis) {
    HDC hdc = dis->hDC;
    RECT rc = dis->rcItem;
    const bool isPrimary = (dis->CtlID == ID_BTN_INSTALL || dis->CtlID == ID_BTN_LAUNCH);
    const bool disabled = (dis->itemState & ODS_DISABLED) != 0;
    const bool pressed = (dis->itemState & ODS_SELECTED) != 0;

    COLORREF bg = isPrimary ? (pressed ? kAccentHover : kAccent) : (pressed ? kBgSunken : kBgSurface);
    COLORREF fg = isPrimary ? RGB(0xFC, 0xFA, 0xF5) : kInkPrimary;
    if (disabled) {
        bg = kBgSunken;
        fg = kInkSecondary;
    }

    HBRUSH hbr = CreateSolidBrush(bg);
    HPEN hpen = CreatePen(PS_SOLID, 1, isPrimary ? bg : kHairline);
    HGDIOBJ oldB = SelectObject(hdc, hbr);
    HGDIOBJ oldP = SelectObject(hdc, hpen);
    RoundRect(hdc, rc.left, rc.top, rc.right, rc.bottom, 12, 12);
    SelectObject(hdc, oldB);
    SelectObject(hdc, oldP);
    DeleteObject(hbr);
    DeleteObject(hpen);

    wchar_t text[128]{};
    GetWindowTextW(dis->hwndItem, text, 128);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, fg);
    HGDIOBJ oldF = SelectObject(hdc, isPrimary ? g_state.fontBold : g_state.fontUi);
    DrawTextW(hdc, text, -1, &rc, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
    SelectObject(hdc, oldF);
}

void paintMainWindow(HWND hwnd) {
    PAINTSTRUCT ps;
    HDC hdc = BeginPaint(hwnd, &ps);
    RECT cr{};
    GetClientRect(hwnd, &cr);

    // Fill warm xuan-paper background
    FillRect(hdc, &cr, g_state.brCanvas);

    // Top-right warm decorative amber accent bar
    RECT accentStrip{36, 28, 84, 32};
    HBRUSH ab = CreateSolidBrush(kAccent);
    FillRect(hdc, &accentStrip, ab);
    DeleteObject(ab);

    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, kInkPrimary);
    HGDIOBJ oldF = SelectObject(hdc, g_state.fontTitle);
    RECT rTitle{36, 42, cr.right - 36, 80};
    DrawTextW(hdc, L"InkDesk · 墨纸书台", -1, &rTitle, DT_LEFT | DT_SINGLELINE);

    SetTextColor(hdc, kInkSecondary);
    SelectObject(hdc, g_state.fontSub);
    RECT rSub{36, 82, cr.right - 36, 108};
    DrawTextW(hdc, L"Kindle Paperwhite 6 最优管理、漫画固定版式转换与 Calibre 协作桌面端", -1, &rSub, DT_LEFT | DT_SINGLELINE);

    // Central floating paper card
    RECT card{36, 124, cr.right - 36, 304};
    HPEN cardPen = CreatePen(PS_SOLID, 1, kHairline);
    HGDIOBJ oldP = SelectObject(hdc, cardPen);
    HGDIOBJ oldB = SelectObject(hdc, g_state.brSurface);
    RoundRect(hdc, card.left, card.top, card.right, card.bottom, 16, 16);
    SelectObject(hdc, oldB);
    SelectObject(hdc, oldP);
    DeleteObject(cardPen);

    // Card inner label
    SetTextColor(hdc, kInkSecondary);
    SelectObject(hdc, g_state.fontUi);
    RECT rLbl{56, 142, cr.right - 56, 164};
    DrawTextW(hdc, L"安装位置（推荐 D 盘，自动保留缓存于安装目录不占 C 盘）", -1, &rLbl, DT_LEFT | DT_SINGLELINE);

    // Progress bar & status
    RECT rStatus{36, 322, cr.right - 36, 346};
    SetTextColor(hdc, g_state.finished && g_state.ok ? kSage : kInkSecondary);
    SelectObject(hdc, g_state.fontUi);
    DrawTextW(hdc, g_state.statusText.c_str(), -1, &rStatus, DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS);

    RECT barTrack{36, 354, cr.right - 36, 363};
    HBRUSH trB = CreateSolidBrush(kBgSunken);
    HPEN trP = CreatePen(PS_SOLID, 1, kHairline);
    SelectObject(hdc, trB);
    SelectObject(hdc, trP);
    RoundRect(hdc, barTrack.left, barTrack.top, barTrack.right, barTrack.bottom, 8, 8);
    DeleteObject(trB);
    DeleteObject(trP);

    if (g_state.progress > 0) {
        const int fillW = static_cast<int>((barTrack.right - barTrack.left) * (g_state.progress / 100.0));
        if (fillW > 4) {
            RECT fillR{barTrack.left, barTrack.top, barTrack.left + fillW, barTrack.bottom};
            HBRUSH fB = CreateSolidBrush(g_state.progress >= 100 ? kSage : kAccent);
            HPEN fP = CreatePen(PS_SOLID, 1, g_state.progress >= 100 ? kSage : kAccent);
            SelectObject(hdc, fB);
            SelectObject(hdc, fP);
            RoundRect(hdc, fillR.left, fillR.top, fillR.right, fillR.bottom, 8, 8);
            DeleteObject(fB);
            DeleteObject(fP);
        }
    }

    SelectObject(hdc, oldF);
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK setupWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            g_state.hwnd = hwnd;
            g_state.brCanvas = CreateSolidBrush(kBgCanvas);
            g_state.brSurface = CreateSolidBrush(kBgSurface);
            g_state.fontTitle = CreateFontW(-26, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                            DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"STSong");
            g_state.fontSub = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                          DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
            g_state.fontUi = CreateFontW(-14, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE,
                                         DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");
            g_state.fontBold = CreateFontW(-14, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE,
                                           DEFAULT_CHARSET, 0, 0, CLEARTYPE_QUALITY, 0, L"Microsoft YaHei UI");

            constexpr DWORD kDwmCaptionColor = 35;
            constexpr DWORD kDwmTextColor = 36;
            COLORREF cap = kBgCanvas;
            COLORREF txt = kInkPrimary;
            DwmSetWindowAttribute(hwnd, kDwmCaptionColor, &cap, sizeof(cap));
            DwmSetWindowAttribute(hwnd, kDwmTextColor, &txt, sizeof(txt));

            g_state.editDir = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", g_state.installDir.c_str(),
                                              WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL,
                                              56, 174, 412, 32, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_EDIT_DIR)), nullptr, nullptr);
            SendMessageW(g_state.editDir, WM_SETFONT, reinterpret_cast<WPARAM>(g_state.fontUi), TRUE);

            g_state.btnBrowse = CreateWindowW(L"BUTTON", L"浏览...",
                                              WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                              480, 173, 84, 34, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_BTN_BROWSE)), nullptr, nullptr);

            g_state.chkDesktop = CreateWindowW(L"BUTTON", L"创建桌面快捷方式（InkDesk 墨纸书台）",
                                               WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                                               56, 224, 360, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_CHK_DESKTOP)), nullptr, nullptr);
            SendMessageW(g_state.chkDesktop, WM_SETFONT, reinterpret_cast<WPARAM>(g_state.fontUi), TRUE);
            SendMessageW(g_state.chkDesktop, BM_SETCHECK, BST_CHECKED, 0);

            g_state.chkStartMenu = CreateWindowW(L"BUTTON", L"创建开始菜单快捷方式并注册标准卸载项",
                                                 WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX,
                                                 56, 256, 360, 24, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_CHK_STARTMENU)), nullptr, nullptr);
            SendMessageW(g_state.chkStartMenu, WM_SETFONT, reinterpret_cast<WPARAM>(g_state.fontUi), TRUE);
            SendMessageW(g_state.chkStartMenu, BM_SETCHECK, BST_CHECKED, 0);

            g_state.btnClose = CreateWindowW(L"BUTTON", L"取消",
                                             WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                             356, 386, 100, 38, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_BTN_CLOSE)), nullptr, nullptr);

            g_state.btnInstall = CreateWindowW(L"BUTTON", L"开始安装",
                                               WS_CHILD | WS_VISIBLE | BS_OWNERDRAW,
                                               468, 386, 116, 38, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_BTN_INSTALL)), nullptr, nullptr);

            g_state.btnLaunch = CreateWindowW(L"BUTTON", L"立即启动",
                                              WS_CHILD | BS_OWNERDRAW,
                                              468, 386, 116, 38, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(ID_BTN_LAUNCH)), nullptr, nullptr);
            return 0;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN: {
            HDC hdc = reinterpret_cast<HDC>(wp);
            SetBkColor(hdc, kBgSurface);
            SetTextColor(hdc, kInkPrimary);
            return reinterpret_cast<LRESULT>(g_state.brSurface);
        }
        case WM_DRAWITEM: {
            drawOwnerButton(reinterpret_cast<DRAWITEMSTRUCT*>(lp));
            return TRUE;
        }
        case WM_COMMAND: {
            const int id = LOWORD(wp);
            if (id == ID_BTN_BROWSE && !g_state.installing) {
                BROWSEINFOW bi{};
                bi.hwndOwner = hwnd;
                bi.lpszTitle = L"选择 InkDesk 安装文件夹";
                bi.ulFlags = BIF_RETURNONLYFSDIRS | BIF_NEWDIALOGSTYLE;
                PIDLIST_ABSOLUTE pidl = SHBrowseForFolderW(&bi);
                if (pidl) {
                    wchar_t path[MAX_PATH]{};
                    if (SHGetPathFromIDListW(pidl, path)) {
                        std::wstring chosen = path;
                        if (chosen.size() > 3 && chosen.back() == L'\\') chosen.pop_back();
                        if (chosen.rfind(L"InkDesk") == std::wstring::npos) chosen += L"\\InkDesk";
                        SetWindowTextW(g_state.editDir, chosen.c_str());
                    }
                    CoTaskMemFree(pidl);
                }
            } else if (id == ID_BTN_INSTALL && !g_state.installing) {
                wchar_t buf[MAX_PATH]{};
                GetWindowTextW(g_state.editDir, buf, MAX_PATH);
                g_state.installDir = buf;
                g_state.desktopShortcut = (SendMessageW(g_state.chkDesktop, BM_GETCHECK, 0, 0) == BST_CHECKED);
                g_state.startMenuShortcut = (SendMessageW(g_state.chkStartMenu, BM_GETCHECK, 0, 0) == BST_CHECKED);
                g_state.installing = true;
                EnableWindow(g_state.editDir, FALSE);
                EnableWindow(g_state.btnBrowse, FALSE);
                EnableWindow(g_state.chkDesktop, FALSE);
                EnableWindow(g_state.chkStartMenu, FALSE);
                EnableWindow(g_state.btnInstall, FALSE);
                EnableWindow(g_state.btnClose, FALSE);

                {
                    std::lock_guard<std::mutex> lock(g_state.workerMutex);
                    // Join any previous, already-finished worker before reusing the handle.
                    if (g_state.worker.joinable()) g_state.worker.join();
                    g_state.worker = std::thread([hwnd]() {
                        std::wstring err;
                        const bool ok = performInstall(
                            g_state.installDir,
                            g_state.desktopShortcut,
                            g_state.startMenuShortcut,
                            [hwnd](int pct, const std::wstring& txt) {
                                auto* copy = new std::wstring(txt);
                                if (!PostMessageW(hwnd, WM_INSTALL_PROGRESS, static_cast<WPARAM>(pct),
                                                  reinterpret_cast<LPARAM>(copy))) {
                                    delete copy; // window already gone: never leak the payload
                                }
                            },
                            err);
                        auto* errCopy = new std::wstring(err);
                        if (!PostMessageW(hwnd, WM_INSTALL_DONE, ok ? 1 : 0, reinterpret_cast<LPARAM>(errCopy))) {
                            delete errCopy;
                        }
                    });
                }
            } else if (id == ID_BTN_LAUNCH) {
                const std::wstring exe = g_state.installDir + L"\\InkDesk.exe";
                ShellExecuteW(nullptr, L"open", exe.c_str(), nullptr, g_state.installDir.c_str(), SW_SHOWNORMAL);
                DestroyWindow(hwnd);
            } else if (id == ID_BTN_CLOSE && !g_state.installing) {
                DestroyWindow(hwnd);
            }
            return 0;
        }
        case WM_INSTALL_PROGRESS: {
            g_state.progress = static_cast<int>(wp);
            auto* txt = reinterpret_cast<std::wstring*>(lp);
            if (txt) {
                g_state.statusText = *txt;
                delete txt;
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_INSTALL_DONE: {
            g_state.installing = false;
            g_state.finished = true;
            g_state.ok = (wp != 0);
            auto* err = reinterpret_cast<std::wstring*>(lp);
            if (!g_state.ok && err && !err->empty()) {
                g_state.statusText = L"安装失败：" + *err;
                MessageBoxW(hwnd, err->c_str(), L"安装失败", MB_OK | MB_ICONERROR);
                EnableWindow(g_state.btnInstall, TRUE);
                EnableWindow(g_state.editDir, TRUE);
                EnableWindow(g_state.btnBrowse, TRUE);
            } else {
                ShowWindow(g_state.btnInstall, SW_HIDE);
                ShowWindow(g_state.btnLaunch, SW_SHOW);
                SetWindowTextW(g_state.btnClose, L"完成");
            }
            delete err;
            EnableWindow(g_state.btnClose, TRUE);
            g_state.joinWorker(); // worker has posted WM_INSTALL_DONE and is finishing
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_CLOSE:
            // Refuse to tear the window down mid-install: destroying it would close the
            // message target while the worker still owns the install directory.
            if (g_state.installing.load()) {
                MessageBoxW(hwnd,
                            L"安装正在进行中，请等待安装完成后再关闭窗口。",
                            L"安装尚未完成", MB_OK | MB_ICONWARNING);
                return 0;
            }
            g_state.joinWorker();
            DestroyWindow(hwnd);
            return 0;
        case WM_PAINT:
            paintMainWindow(hwnd);
            return 0;
        case WM_DESTROY:
            // Final safety net: never let a joinable worker outlive the window / state.
            g_state.joinWorker();
            if (g_state.brCanvas) DeleteObject(g_state.brCanvas);
            if (g_state.brSurface) DeleteObject(g_state.brSurface);
            if (g_state.fontTitle) DeleteObject(g_state.fontTitle);
            if (g_state.fontSub) DeleteObject(g_state.fontSub);
            if (g_state.fontUi) DeleteObject(g_state.fontUi);
            if (g_state.fontBold) DeleteObject(g_state.fontBold);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nCmdShow) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    // The UI thread hosts SHBrowseForFolderW and shell links, so it needs OLE
    // (single-threaded apartment) rather than a bare CoInitializeEx.
    const bool oleInited = SUCCEEDED(OleInitialize(nullptr));

    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    bool uninstall = false;
    bool silent = false;
    std::wstring customDir;
    for (int i = 1; i < argc; ++i) {
        const std::wstring a = argv[i];
        if (a == L"--uninstall") uninstall = true;
        else if (a == L"--silent") silent = true;
        else if (a == L"--dir" && i + 1 < argc) customDir = argv[++i];
    }
    if (argv) LocalFree(argv);

    if (uninstall) {
        const int rc = performUninstall(silent);
        if (oleInited) OleUninitialize();
        return rc;
    }

    if (!customDir.empty()) g_state.installDir = customDir;

    if (silent) {
        std::wstring err;
        const bool ok = performInstall(g_state.installDir, true, true, nullptr, err);
        if (oleInited) OleUninitialize();
        return ok ? 0 : 1;
    }

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = setupWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(hInst, L"IDI_SETUP_ICON");
    wc.lpszClassName = L"InkDeskSetupWndClass";
    RegisterClassExW(&wc);

    constexpr int kW = 636;
    constexpr int kH = 480;
    const int sx = (GetSystemMetrics(SM_CXSCREEN) - kW) / 2;
    const int sy = (GetSystemMetrics(SM_CYSCREEN) - kH) / 2;

    HWND hwnd = CreateWindowExW(
        0, wc.lpszClassName, L"安装 InkDesk 墨纸书台",
        WS_OVERLAPPED | WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX,
        sx, sy, kW, kH, nullptr, nullptr, hInst, nullptr);

    if (!hwnd) {
        if (oleInited) OleUninitialize();
        return 1;
    }

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    // WM_DESTROY already joined the worker; this is a defensive final join.
    g_state.joinWorker();
    if (oleInited) OleUninitialize();
    return 0;
}
