#include "main.h"
#include <cstdio>

// JSON Helper implementation
std::wstring JsonHelper::EscapeJsonString(const std::wstring& str) {
    std::wstring result;
    for (size_t i = 0; i < str.length(); ++i) {
        wchar_t c = str[i];
        switch (c) {
        case L'\\': result += L"\\\\"; break;
        case L'\"': result += L"\\\""; break;
        case L'\b': result += L"\\b"; break;
        case L'\f': result += L"\\f"; break;
        case L'\n': result += L"\\n"; break;
        case L'\r': result += L"\\r"; break;
        case L'\t': result += L"\\t"; break;
        default:
            if (c <= L'\x1f') {
                wchar_t buf[7];
                swprintf_s(buf, L"\\u%04x", c);
                result += buf;
            }
            else {
                result += c;
            }
            break;
        }
    }
    return result;
}

std::wstring JsonHelper::UnescapeJsonString(const std::wstring& str) {
    std::wstring result;
    for (size_t i = 0; i < str.length(); ++i) {
        if (str[i] == L'\\' && i + 1 < str.length()) {
            switch (str[i + 1]) {
            case L'\\': result += L'\\'; break;
            case L'\"': result += L'\"'; break;
            case L'b': result += L'\b'; break;
            case L'f': result += L'\f'; break;
            case L'n': result += L'\n'; break;
            case L'r': result += L'\r'; break;
            case L't': result += L'\t'; break;
            case L'u':
                if (i + 5 < str.length()) {
                    std::wstring hex = str.substr(i + 2, 4);
                    wchar_t unicodeChar = static_cast<wchar_t>(std::wcstoul(hex.c_str(), nullptr, 16));
                    result += unicodeChar;
                    i += 5;
                }
                break;
            default:
                result += str[i + 1];
                break;
            }
            ++i;
        }
        else {
            result += str[i];
        }
    }
    return result;
}

std::wstring JsonHelper::CreateRequest(int cmd, const std::wstring& rid, const std::wstring& data) {
    std::wstring request = L"{";
    request += L"\"cmd\":" + std::to_wstring(cmd);
    request += L",\"rid\":\"" + EscapeJsonString(rid) + L"\"";

    if (!data.empty() && cmd == 1) {
        request += L",\"data\":\"" + EscapeJsonString(data) + L"\"";
    }

    request += L"}";
    return request;
}

bool JsonHelper::ParseResponse(const std::string& response, std::wstring& outRid, std::wstring& outData, std::wstring& outStatus) {
    std::wstring wideResponse = ProcessManager::Utf8ToWide(response);

    // Find rid
    size_t ridStart = wideResponse.find(L"\"rid\":\"");
    if (ridStart != std::wstring::npos) {
        ridStart += 7;
        size_t ridEnd = wideResponse.find(L"\"", ridStart);
        if (ridEnd != std::wstring::npos) {
            outRid = UnescapeJsonString(wideResponse.substr(ridStart, ridEnd - ridStart));
        }
    }

    // Find data - handle both quoted string and possible unquoted values
    size_t dataStart = wideResponse.find(L"\"data\":\"");
    if (dataStart != std::wstring::npos) {
        dataStart += 8;
        // Find the closing quote, but handle escaped quotes
        size_t dataEnd = dataStart;
        while (dataEnd < wideResponse.length()) {
            if (wideResponse[dataEnd] == L'\"' && (dataEnd == dataStart || wideResponse[dataEnd - 1] != L'\\')) {
                break;
            }
            dataEnd++;
        }
        if (dataEnd < wideResponse.length()) {
            outData = UnescapeJsonString(wideResponse.substr(dataStart, dataEnd - dataStart));
        }
    }

    // Find status - handle both quoted string and boolean
    size_t statusStart = wideResponse.find(L"\"status\":");
    if (statusStart != std::wstring::npos) {
        statusStart += 9;
        // Skip whitespace
        while (statusStart < wideResponse.length() && (wideResponse[statusStart] == L' ' || wideResponse[statusStart] == L'\t')) {
            statusStart++;
        }
        if (statusStart < wideResponse.length()) {
            if (wideResponse[statusStart] == L'\"') {
                // Quoted string
                statusStart++;
                size_t statusEnd = wideResponse.find(L"\"", statusStart);
                if (statusEnd != std::wstring::npos) {
                    outStatus = wideResponse.substr(statusStart, statusEnd - statusStart);
                }
            }
            else {
                // Boolean or unquoted value
                size_t statusEnd = statusStart;
                while (statusEnd < wideResponse.length() && 
                       wideResponse[statusEnd] != L',' && 
                       wideResponse[statusEnd] != L'}' && 
                       wideResponse[statusEnd] != L' ' &&
                       wideResponse[statusEnd] != L'\t' &&
                       wideResponse[statusEnd] != L'\n' &&
                       wideResponse[statusEnd] != L'\r') {
                    statusEnd++;
                }
                outStatus = wideResponse.substr(statusStart, statusEnd - statusStart);
            }
        }
    }

    return !outRid.empty();
}

ProcessManager::ProcessManager(HINSTANCE hInstance)
    : hInstance(hInstance), hMainWnd(nullptr), isInTray(false),
    stopThread(false), isAdmin(false), hMutex(nullptr) {
}

ProcessManager::~ProcessManager() {
    stopThread = true;
    if (updateThread.joinable()) {
        updateThread.join();
    }

    if (hMutex) {
        ReleaseMutex(hMutex);
        CloseHandle(hMutex);
    }

    if (isInTray) {
        Shell_NotifyIcon(NIM_DELETE, &nid);
    }
}

bool ProcessManager::Initialize() {
    // Prevent multiple instances
    hMutex = CreateMutex(NULL, FALSE, L"TaskManagerApp");
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        return false;
    }

    // Initialize common controls
    INITCOMMONCONTROLSEX icex;
    icex.dwSize = sizeof(INITCOMMONCONTROLSEX);
    icex.dwICC = ICC_LISTVIEW_CLASSES | ICC_BAR_CLASSES;
    InitCommonControlsEx(&icex);

    // Register window class
    WNDCLASSEX wc = {};
    wc.cbSize = sizeof(WNDCLASSEX);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    wc.lpszClassName = L"ProcessManager";
    wc.hIconSm = LoadIcon(NULL, IDI_APPLICATION);

    if (!RegisterClassEx(&wc)) {
        return false;
    }

    return true;
}

int ProcessManager::Run() {
    // Create window with minimum size
    hMainWnd = CreateWindowEx(
        0,
        L"ProcessManager",
        L"Windows Process Manager",
        WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN,
        CW_USEDEFAULT, CW_USEDEFAULT,
        300, 450,
        NULL, NULL, hInstance, this
    );

    if (!hMainWnd) {
        return 1;
    }

    // Check admin status and update button
    CheckAdminStatus();
    UpdateAdminButton();

    // Show window
    ShowWindow(hMainWnd, SW_SHOW);
    UpdateWindow(hMainWnd);

    // Start process update thread
    updateThread = std::thread(&ProcessManager::UpdateProcessList, this);

    // Message loop
    MSG msg;
    while (GetMessage(&msg, NULL, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
    }

    return (int)msg.wParam;
}

LRESULT CALLBACK ProcessManager::WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ProcessManager* pManager = nullptr;

    if (msg == WM_NCCREATE) {
        CREATESTRUCT* pCreate = reinterpret_cast<CREATESTRUCT*>(lParam);
        pManager = reinterpret_cast<ProcessManager*>(pCreate->lpCreateParams);
        SetWindowLongPtr(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pManager));
    }
    else {
        pManager = reinterpret_cast<ProcessManager*>(GetWindowLongPtr(hWnd, GWLP_USERDATA));
    }

    if (pManager) {
        return pManager->HandleMessage(hWnd, msg, wParam, lParam);
    }

    return DefWindowProc(hWnd, msg, wParam, lParam);
}

LRESULT ProcessManager::HandleMessage(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_CREATE:
        CreateControls(hWnd);
        break;

    case WM_SIZE:
        UpdateLayout();
        break;

    case WM_GETMINMAXINFO:
    {
        MINMAXINFO* pMMI = (MINMAXINFO*)lParam;
        pMMI->ptMinTrackSize.x = 300;
        pMMI->ptMinTrackSize.y = 450; // Increased to fit all buttons with margins
        return 0;
    }

    case WM_COMMAND:
    {
        int id = LOWORD(wParam);
        switch (id) {
        case ID_END_TASK:
            EndSelectedProcess();
            break;
        case ID_RESTART_ADMIN:
            RestartAsAdmin();
            break;
        case ID_SEND_DATA:
            std::thread(&ProcessManager::SendProcessData, this).detach();
            break;
        case ID_GET_DATA:
            std::thread(&ProcessManager::GetServerData, this).detach();
            break;
        }
        break;
    }

    case WM_USER + 1: // Update process list
        UpdateProcessListView();
        break;

    case WM_CLOSE:
        MinimizeToTray();
        return 0;

    case WM_DESTROY:
        PostQuitMessage(0);
        break;

    case WM_SYSCOMMAND:
        if ((wParam & 0xFFF0) == SC_MINIMIZE) {
            MinimizeToTray();
            return 0;
        }
        return DefWindowProc(hWnd, msg, wParam, lParam);

    case WM_TRAYICON:
        if (lParam == WM_LBUTTONDBLCLK) {
            RestoreFromTray();
        }
        else if (lParam == WM_RBUTTONUP) {
            POINT pt;
            GetCursorPos(&pt);

            HMENU hMenu = CreatePopupMenu();
            InsertMenu(hMenu, 0, MF_BYPOSITION | MF_STRING, 1, L"Show");
            InsertMenu(hMenu, 1, MF_BYPOSITION | MF_STRING, 2, L"Exit");

            SetForegroundWindow(hMainWnd);
            int cmd = TrackPopupMenu(hMenu, TPM_RETURNCMD | TPM_NONOTIFY, pt.x, pt.y, 0, hMainWnd, NULL);
            DestroyMenu(hMenu);

            if (cmd == 1) {
                RestoreFromTray();
            }
            else if (cmd == 2) {
                DestroyWindow(hMainWnd);
            }
        }
        break;

    default:
        return DefWindowProc(hWnd, msg, wParam, lParam);
    }

    return 0;
}

void ProcessManager::CreateControls(HWND hWnd) {
    // Create list view for processes
    hProcessList = CreateWindowEx(
        WS_EX_CLIENTEDGE,
        WC_LISTVIEW,
        L"",
        WS_CHILD | WS_VISIBLE | LVS_REPORT | LVS_SINGLESEL | WS_VSCROLL | LVS_SHOWSELALWAYS,
        10, 10, 280, 280,
        hWnd,
        NULL,
        hInstance,
        NULL
    );

    // Set extended styles for better appearance
    ListView_SetExtendedListViewStyle(hProcessList, LVS_EX_FULLROWSELECT | LVS_EX_GRIDLINES | LVS_EX_DOUBLEBUFFER);

    // Add only 2 columns: PID and Name
    LVCOLUMN lvc = {};
    lvc.mask = LVCF_TEXT | LVCF_WIDTH | LVCF_SUBITEM;

    lvc.iSubItem = 0;
    lvc.pszText = (LPWSTR)L"PID";
    lvc.cx = 100;
    ListView_InsertColumn(hProcessList, 0, &lvc);

    lvc.iSubItem = 1;
    lvc.pszText = (LPWSTR)L"Name";
    lvc.cx = 170;
    ListView_InsertColumn(hProcessList, 1, &lvc);

    // Create buttons - centered horizontally, arranged vertically
    int buttonWidth = 120;
    int buttonHeight = 30;
    int buttonSpacing = 10;
    int buttonX = 90; // Centered: (300 - 120) / 2 = 90
    int startY = 300;
    
    hEndTaskBtn = CreateWindow(
        L"BUTTON",
        L"End Task",
        WS_TABSTOP | WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
        buttonX, startY, buttonWidth, buttonHeight,
        hWnd,
        (HMENU)ID_END_TASK,
        hInstance,
        NULL
    );

    hRestartAdminBtn = CreateWindow(
        L"BUTTON",
        L"Restart with Admin",
        WS_TABSTOP | WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
        buttonX, startY + buttonHeight + buttonSpacing, buttonWidth, buttonHeight,
        hWnd,
        (HMENU)ID_RESTART_ADMIN,
        hInstance,
        NULL
    );

    hSendDataBtn = CreateWindow(
        L"BUTTON",
        L"Send Data",
        WS_TABSTOP | WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
        buttonX, startY + 2 * (buttonHeight + buttonSpacing), buttonWidth, buttonHeight,
        hWnd,
        (HMENU)ID_SEND_DATA,
        hInstance,
        NULL
    );

    hGetDataBtn = CreateWindow(
        L"BUTTON",
        L"Get Data",
        WS_TABSTOP | WS_VISIBLE | WS_CHILD | BS_PUSHBUTTON,
        buttonX, startY + 3 * (buttonHeight + buttonSpacing), buttonWidth, buttonHeight,
        hWnd,
        (HMENU)ID_GET_DATA,
        hInstance,
        NULL
    );

    // Initialize tray icon
    nid.cbSize = sizeof(NOTIFYICONDATA);
    nid.hWnd = hWnd;
    nid.uID = 1;
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    nid.uCallbackMessage = WM_TRAYICON;
    nid.hIcon = LoadIcon(NULL, IDI_APPLICATION);
    wcscpy_s(nid.szTip, L"Process Manager");

    // Set initial admin button state
    UpdateAdminButton();
}

void ProcessManager::UpdateLayout() {
    RECT rect;
    GetClientRect(hMainWnd, &rect);
    int width = rect.right - rect.left;
    int height = rect.bottom - rect.top;

    // Calculate positions
    int buttonWidth = 120;
    int buttonHeight = 30;
    int buttonSpacing = 10;
    int bottomMargin = 10; // Margin from bottom edge
    int totalButtonsHeight = 4 * buttonHeight + 3 * buttonSpacing; // 4 buttons + 3 spacings
    
    // Center buttons horizontally
    int buttonX = (width - buttonWidth) / 2; // Center horizontally
    
    // Calculate start Y position so buttons fit with bottom margin
    int startY = height - totalButtonsHeight - bottomMargin;
    
    // Ensure buttons don't go above a minimum position
    int minStartY = 250;
    if (startY < minStartY) {
        startY = minStartY;
    }
    
    // Calculate list height based on button position
    int listWidth = width - 20;
    int listHeight = startY - 20; // Space above buttons with 10px margin

    // Resize list view
    if (hProcessList) {
        SetWindowPos(hProcessList, NULL, 10, 10, listWidth, listHeight, SWP_NOZORDER);
        // Adjust column widths
        ListView_SetColumnWidth(hProcessList, 0, 100);
        ListView_SetColumnWidth(hProcessList, 1, listWidth - 120);
    }

    // Reposition buttons - vertically, with proper spacing from bottom
    if (hEndTaskBtn) {
        SetWindowPos(hEndTaskBtn, NULL, buttonX, startY, buttonWidth, buttonHeight, SWP_NOZORDER);
    }
    if (hRestartAdminBtn) {
        SetWindowPos(hRestartAdminBtn, NULL, buttonX, startY + buttonHeight + buttonSpacing, buttonWidth, buttonHeight, SWP_NOZORDER);
    }
    if (hSendDataBtn) {
        SetWindowPos(hSendDataBtn, NULL, buttonX, startY + 2 * (buttonHeight + buttonSpacing), buttonWidth, buttonHeight, SWP_NOZORDER);
    }
    if (hGetDataBtn) {
        SetWindowPos(hGetDataBtn, NULL, buttonX, startY + 3 * (buttonHeight + buttonSpacing), buttonWidth, buttonHeight, SWP_NOZORDER);
    }
}

void ProcessManager::UpdateProcessList() {
    while (!stopThread) {
        RefreshProcessList();
        std::this_thread::sleep_for(std::chrono::seconds(3));
    }
}

void ProcessManager::RefreshProcessList() {
    std::map<DWORD, std::wstring> newProcesses;

    HANDLE hSnapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (hSnapshot == INVALID_HANDLE_VALUE) {
        return;
    }

    PROCESSENTRY32 pe32;
    pe32.dwSize = sizeof(PROCESSENTRY32);

    if (Process32First(hSnapshot, &pe32)) {
        do {
            newProcesses[pe32.th32ProcessID] = pe32.szExeFile;
        } while (Process32Next(hSnapshot, &pe32));
    }

    CloseHandle(hSnapshot);

    // Update internal list
    {
        std::lock_guard<std::mutex> lock(processesMutex);
        processes = std::move(newProcesses);
    }

    // Update UI in main thread
    if (hMainWnd) {
        PostMessage(hMainWnd, WM_USER + 1, 0, 0);
    }
}

void ProcessManager::UpdateProcessListView() {
    // Save current scroll position and selection BEFORE disabling redraw
    int scrollPos = ListView_GetTopIndex(hProcessList);
    DWORD selectedPid = GetSelectedProcessId();

    // Disable redrawing during update
    SendMessage(hProcessList, WM_SETREDRAW, FALSE, 0);

    std::lock_guard<std::mutex> lock(processesMutex);

    // Clear existing items
    ListView_DeleteAllItems(hProcessList);

    // Add processes to list view
    int index = 0;
    int selectedIndex = -1;

    for (auto it = processes.begin(); it != processes.end(); ++it) {
        DWORD pid = it->first;
        const std::wstring& name = it->second;

        std::wstring pidStr = std::to_wstring(pid);

        LVITEM lvi = {};
        lvi.mask = LVIF_TEXT | LVIF_PARAM;
        lvi.iItem = index;
        lvi.iSubItem = 0;
        lvi.pszText = &pidStr[0];
        lvi.lParam = pid;
        ListView_InsertItem(hProcessList, &lvi);

        std::wstring nameCopy = name;
        ListView_SetItemText(hProcessList, index, 1, &nameCopy[0]);

        if (pid == selectedPid) {
            selectedIndex = index;
        }

        index++;
    }

    // Restore selection
    if (selectedIndex != -1) {
        ListView_SetItemState(hProcessList, selectedIndex, LVIS_SELECTED | LVIS_FOCUSED, LVIS_SELECTED | LVIS_FOCUSED);
    }

    // Restore scroll position
    int itemCount = ListView_GetItemCount(hProcessList);
    if (itemCount > 0) {
        int targetIndex = scrollPos;
        if (targetIndex >= itemCount) {
            targetIndex = itemCount - 1;
        }

        int currentTop = ListView_GetTopIndex(hProcessList);
        RECT itemRect{};
        if (!ListView_GetItemRect(hProcessList, currentTop, &itemRect, LVIR_BOUNDS)) {
            ListView_GetItemRect(hProcessList, 0, &itemRect, LVIR_BOUNDS);
        }

        int itemHeight = itemRect.bottom - itemRect.top;
        int deltaItems = targetIndex - currentTop;
        if (itemHeight > 0 && deltaItems != 0) {
            ListView_Scroll(hProcessList, 0, deltaItems * itemHeight);
        }
    }

    // Enable redrawing
    SendMessage(hProcessList, WM_SETREDRAW, TRUE, 0);
    RedrawWindow(hProcessList, NULL, NULL, RDW_ERASE | RDW_FRAME | RDW_INVALIDATE | RDW_ALLCHILDREN);
}

DWORD ProcessManager::GetSelectedProcessId() {
    int selectedIndex = ListView_GetNextItem(hProcessList, -1, LVNI_SELECTED);
    if (selectedIndex == -1) {
        return 0;
    }

    LVITEM lvi = {};
    lvi.iItem = selectedIndex;
    lvi.mask = LVIF_PARAM;
    if (ListView_GetItem(hProcessList, &lvi)) {
        return (DWORD)lvi.lParam;
    }

    return 0;
}

bool ProcessManager::IsRunningAsAdmin() {
    BOOL isAdmin = FALSE;
    PSID adminGroup = NULL;

    SID_IDENTIFIER_AUTHORITY ntAuthority = SECURITY_NT_AUTHORITY;
    if (AllocateAndInitializeSid(&ntAuthority, 2, SECURITY_BUILTIN_DOMAIN_RID,
        DOMAIN_ALIAS_RID_ADMINS, 0, 0, 0, 0, 0, 0, &adminGroup)) {
        if (!CheckTokenMembership(NULL, adminGroup, &isAdmin)) {
            isAdmin = FALSE;
        }
        FreeSid(adminGroup);
    }

    return isAdmin == TRUE;
}

void ProcessManager::CheckAdminStatus() {
    isAdmin = IsRunningAsAdmin();
}

void ProcessManager::UpdateAdminButton() {
    if (hRestartAdminBtn) {
        EnableWindow(hRestartAdminBtn, !isAdmin);
        SetWindowText(hRestartAdminBtn,
            isAdmin ? L"Running as Admin" : L"Restart with Admin");
    }
}

void ProcessManager::EndSelectedProcess() {
    DWORD pid = GetSelectedProcessId();
    if (pid == 0) {
        MessageBox(hMainWnd, L"Please select a process first", L"Error", MB_ICONERROR);
        return;
    }

    if (MessageBox(hMainWnd, L"Are you sure you want to end this process?", L"Confirm", MB_YESNO | MB_ICONQUESTION) != IDYES) {
        return;
    }

    HANDLE hProcess = OpenProcess(PROCESS_TERMINATE, FALSE, pid);
    if (hProcess) {
        if (TerminateProcess(hProcess, 0)) {
            MessageBox(hMainWnd, L"Process terminated successfully", L"Success", MB_ICONINFORMATION);
        }
        else {
            DWORD error = GetLastError();
            if (error == ERROR_ACCESS_DENIED) {
                MessageBox(hMainWnd, L"Access denied. Try running as Administrator.", L"Error", MB_ICONERROR);
            }
            else {
                MessageBox(hMainWnd, L"Failed to terminate process", L"Error", MB_ICONERROR);
            }
        }
        CloseHandle(hProcess);
    }
    else {
        DWORD error = GetLastError();
        if (error == ERROR_ACCESS_DENIED) {
            MessageBox(hMainWnd, L"Access denied. Try running as Administrator.", L"Error", MB_ICONERROR);
        }
        else {
            MessageBox(hMainWnd, L"Unable to open process", L"Error", MB_ICONERROR);
        }
    }
}

void ProcessManager::RestartAsAdmin() {
    wchar_t modulePath[MAX_PATH];
    GetModuleFileName(NULL, modulePath, MAX_PATH);
    
    // Get current process ID
    DWORD currentPid = GetCurrentProcessId();

    // Create a batch file that waits for process to close, then starts new app
    wchar_t tempPath[MAX_PATH];
    GetTempPath(MAX_PATH, tempPath);
    wchar_t batPath[MAX_PATH];
    swprintf_s(batPath, MAX_PATH, L"%srestart_admin_%d.bat", tempPath, currentPid);
    
    // Create batch file content
    FILE* batFile = nullptr;
    _wfopen_s(&batFile, batPath, L"w, ccs=UTF-8");
    if (batFile) {
        fwprintf(batFile, L"@echo off\n");
        fwprintf(batFile, L":loop\n");
        fwprintf(batFile, L"tasklist /FI \"PID eq %d\" 2>NUL | find /I \"%d\" >NUL\n", currentPid, currentPid);
        fwprintf(batFile, L"if not errorlevel 1 (\n");
        fwprintf(batFile, L"  timeout /t 1 /nobreak >NUL\n");
        fwprintf(batFile, L"  goto loop\n");
        fwprintf(batFile, L")\n");
        fwprintf(batFile, L"\"%s\"\n", modulePath);
        fwprintf(batFile, L"del \"%%~f0\"\n"); // Delete batch file after execution
        fclose(batFile);
    }
    else {
        MessageBox(hMainWnd, L"Failed to create restart script", L"Error", MB_ICONERROR);
        return;
    }

    SHELLEXECUTEINFO sei = {};
    sei.cbSize = sizeof(sei);
    sei.lpVerb = L"runas";
    sei.lpFile = batPath;
    sei.nShow = SW_HIDE; // Hide cmd window

    if (ShellExecuteEx(&sei)) {
        // Release mutex before closing to allow new instance to start
        if (hMutex) {
            ReleaseMutex(hMutex);
            CloseHandle(hMutex);
            hMutex = nullptr;
        }
        
        // Close current application - batch file will wait and then start new one
        PostQuitMessage(0);
    }
    else {
        // Clean up batch file on error
        DeleteFile(batPath);
        
        DWORD error = GetLastError();
        if (error == ERROR_CANCELLED) {
            MessageBox(hMainWnd, L"Administrator privileges are required for this action", L"Access Denied", MB_ICONWARNING);
        }
        else {
            MessageBox(hMainWnd, L"Failed to restart as administrator", L"Error", MB_ICONERROR);
        }
    }
}

std::wstring ProcessManager::GenerateRid() {
    std::wstringstream ss;
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<int> dis(0, 15);
    std::uniform_int_distribution<int> dis2(8, 11);

    ss << std::hex;
    for (int i = 0; i < 8; i++) {
        ss << dis(gen);
    }
    ss << L"-";
    for (int i = 0; i < 4; i++) {
        ss << dis(gen);
    }
    ss << L"-4";
    for (int i = 0; i < 3; i++) {
        ss << dis(gen);
    }
    ss << L"-";
    ss << dis2(gen);
    for (int i = 0; i < 3; i++) {
        ss << dis(gen);
    }
    ss << L"-";
    for (int i = 0; i < 12; i++) {
        ss << dis(gen);
    }

    return ss.str();
}

std::string ProcessManager::EncryptString(const std::wstring& input) {
    std::string utf8 = WideToUtf8(input);
    
    // Add timestamp and random salt to make each encryption unique
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<int> dis(1, 255);
    
    // Generate multiple random keys for more uniqueness
    char key1 = static_cast<char>(dis(gen));
    char key2 = static_cast<char>(dis(gen));
    char key3 = static_cast<char>(dis(gen));
    
    // Add timestamp-based salt
    SYSTEMTIME st;
    GetSystemTime(&st);
    char timeSalt = static_cast<char>((st.wMilliseconds + st.wSecond * 1000) % 256);
    
    // Create a more complex encryption with multiple passes
    std::string result = utf8;
    
    // First pass: XOR with key1
    for (size_t i = 0; i < result.size(); ++i) {
        unsigned char uc = static_cast<unsigned char>(result[i]);
        uc ^= static_cast<unsigned char>(key1);
        uc = (uc + static_cast<unsigned char>(timeSalt)) % 256;
        result[i] = static_cast<char>(uc);
    }
    
    // Second pass: XOR with key2 (rotating)
    for (size_t i = 0; i < result.size(); ++i) {
        result[i] ^= (key2 + static_cast<char>(i % 256));
    }
    
    // Third pass: XOR with key3
    for (size_t i = 0; i < result.size(); ++i) {
        result[i] ^= key3;
    }
    
    // Prepend keys and salt: [key1][key2][key3][timeSalt][data]
    std::string withKeys = std::string(1, key1) + std::string(1, key2) + 
                          std::string(1, key3) + std::string(1, timeSalt) + result;

    DWORD base64Len = 0;
    CryptBinaryToStringA((BYTE*)withKeys.c_str(), (DWORD)withKeys.length(),
        CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, NULL, &base64Len);

    std::string base64(base64Len, 0);
    CryptBinaryToStringA((BYTE*)withKeys.c_str(), (DWORD)withKeys.length(),
        CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, &base64[0], &base64Len);

    if (!base64.empty() && base64.back() == '\0') {
        base64.pop_back();
    }

    return base64;
}

std::wstring ProcessManager::DecryptString(const std::string& input) {
    DWORD binaryLen = 0;
    CryptStringToBinaryA(input.c_str(), (DWORD)input.length(),
        CRYPT_STRING_BASE64, NULL, &binaryLen, NULL, NULL);

    std::vector<BYTE> binary(binaryLen);
    CryptStringToBinaryA(input.c_str(), (DWORD)input.length(),
        CRYPT_STRING_BASE64, binary.data(), &binaryLen, NULL, NULL);

    if (binary.size() < 5) {
        return L"";
    }

    // Extract keys and salt: [key1][key2][key3][timeSalt][data]
    char key1 = static_cast<char>(binary[0]);
    char key2 = static_cast<char>(binary[1]);
    char key3 = static_cast<char>(binary[2]);
    char timeSalt = static_cast<char>(binary[3]);
    std::string encrypted(binary.begin() + 4, binary.end());

    // Reverse the encryption process
    // Third pass: XOR with key3
    for (size_t i = 0; i < encrypted.size(); ++i) {
        encrypted[i] ^= key3;
    }
    
    // Second pass: XOR with key2 (rotating)
    for (size_t i = 0; i < encrypted.size(); ++i) {
        encrypted[i] ^= (key2 + static_cast<char>(i % 256));
    }
    
    // First pass: reverse XOR with key1 and timeSalt
    for (size_t i = 0; i < encrypted.size(); ++i) {
        unsigned char uc = static_cast<unsigned char>(encrypted[i]);
        uc = (uc - static_cast<unsigned char>(timeSalt) + 256) % 256;
        encrypted[i] = static_cast<char>(uc ^ static_cast<unsigned char>(key1));
    }

    return Utf8ToWide(encrypted);
}

std::wstring ProcessManager::GetProcessDlls(DWORD pid) {
    std::wstring result;
    HANDLE hProcess = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_VM_READ, FALSE, pid);

    if (hProcess) {
        HMODULE hModules[1024];
        DWORD cbNeeded;

        if (EnumProcessModules(hProcess, hModules, sizeof(hModules), &cbNeeded)) {
            int moduleCount = cbNeeded / sizeof(HMODULE);

            for (int i = 0; i < moduleCount && i < 100; i++) {
                wchar_t moduleName[MAX_PATH];
                if (GetModuleFileNameEx(hProcess, hModules[i], moduleName, MAX_PATH)) {
                    if (!result.empty()) {
                        result += L";";
                    }

                    wchar_t* fileName = wcsrchr(moduleName, L'\\');
                    if (fileName) {
                        result += (fileName + 1);
                    }
                    else {
                        result += moduleName;
                    }
                }
            }
        }

        CloseHandle(hProcess);
    }

    return result;
}

void ProcessManager::SendProcessData() {
    DWORD pid = GetSelectedProcessId();
    if (pid == 0) {
        MessageBox(hMainWnd, L"Please select a process first", L"Error", MB_ICONERROR);
        return;
    }

    std::wstring dlls = GetProcessDlls(pid);
    if (dlls.empty()) {
        MessageBox(hMainWnd, L"No DLLs found for selected process", L"Error", MB_ICONERROR);
        return;
    }

    std::wstring rid = GenerateRid();
    std::string encryptedData = EncryptString(dlls);

    std::wstring requestJson = JsonHelper::CreateRequest(1, rid, Utf8ToWide(encryptedData));

    std::string response;
    if (HttpPostRequest(requestJson, response)) {
        std::wstring outRid, outData, outStatus;
        if (JsonHelper::ParseResponse(response, outRid, outData, outStatus)) {
            if (outStatus == L"true") {
                MessageBox(hMainWnd, L"Data sent successfully", L"Success", MB_ICONINFORMATION);
            }
            else {
                MessageBox(hMainWnd, L"Server returned error", L"Error", MB_ICONERROR);
            }
        }
        else {
            MessageBox(hMainWnd, L"Invalid server response format", L"Error", MB_ICONERROR);
        }
    }
    else {
        MessageBox(hMainWnd, L"Failed to send data to server", L"Error", MB_ICONERROR);
    }
}

void ProcessManager::GetServerData() {
    std::wstring rid = GenerateRid();

    std::wstring requestJson = JsonHelper::CreateRequest(2, rid);

    std::string response;
    if (HttpPostRequest(requestJson, response)) {
        std::wstring outRid, outData, outStatus;
        if (JsonHelper::ParseResponse(response, outRid, outData, outStatus)) {
            if (!outData.empty()) {
                std::wstring decryptedData = DecryptString(WideToUtf8(outData));
                MessageBox(hMainWnd, decryptedData.c_str(), L"Received Data", MB_ICONINFORMATION);
            }
            else {
                MessageBox(hMainWnd, L"No data in server response", L"Error", MB_ICONERROR);
            }
        }
        else {
            MessageBox(hMainWnd, L"Invalid server response format", L"Error", MB_ICONERROR);
        }
    }
    else {
        MessageBox(hMainWnd, L"Failed to get data from server", L"Error", MB_ICONERROR);
    }
}

bool ProcessManager::HttpPostRequest(const std::wstring& data, std::string& response) {
    HINTERNET hSession = NULL;
    HINTERNET hConnect = NULL;
    HINTERNET hRequest = NULL;
    BOOL bResults = FALSE;

    hSession = WinHttpOpen(L"ProcessManager/1.0",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME,
        WINHTTP_NO_PROXY_BYPASS, 0);

    if (!hSession) {
        return false;
    }

    hConnect = WinHttpConnect(hSession, SERVER_URL.c_str(),
        INTERNET_DEFAULT_HTTP_PORT, 0);

    if (!hConnect) {
        WinHttpCloseHandle(hSession);
        return false;
    }

    hRequest = WinHttpOpenRequest(hConnect, L"POST", SERVER_PATH.c_str(),
        NULL, WINHTTP_NO_REFERER,
        WINHTTP_DEFAULT_ACCEPT_TYPES, 0);

    if (!hRequest) {
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return false;
    }

    std::string utf8Data = WideToUtf8(data);

    LPCWSTR headers = L"Content-Type: application/json";

    bResults = WinHttpSendRequest(hRequest,
        headers,
        -1,
        (LPVOID)utf8Data.c_str(),
        (DWORD)utf8Data.length(),
        (DWORD)utf8Data.length(), 0);

    if (bResults) {
        bResults = WinHttpReceiveResponse(hRequest, NULL);
    }

    if (bResults) {
        DWORD dwSize = 0;
        do {
            dwSize = 0;
            if (!WinHttpQueryDataAvailable(hRequest, &dwSize)) {
                bResults = FALSE;
                break;
            }

            if (dwSize == 0) {
                break;
            }

            std::vector<char> buffer(dwSize + 1);
            DWORD dwDownloaded = 0;

            if (WinHttpReadData(hRequest, (LPVOID)buffer.data(),
                dwSize, &dwDownloaded)) {
                response.append(buffer.data(), dwDownloaded);
            }
            else {
                bResults = FALSE;
                break;
            }
        } while (dwSize > 0);
    }

    if (hRequest) WinHttpCloseHandle(hRequest);
    if (hConnect) WinHttpCloseHandle(hConnect);
    if (hSession) WinHttpCloseHandle(hSession);

    return bResults == TRUE;
}

void ProcessManager::MinimizeToTray() {
    ShowWindow(hMainWnd, SW_HIDE);
    Shell_NotifyIcon(NIM_ADD, &nid);
    isInTray = true;
}

void ProcessManager::RestoreFromTray() {
    ShowWindow(hMainWnd, SW_SHOW);
    SetForegroundWindow(hMainWnd);
    Shell_NotifyIcon(NIM_DELETE, &nid);
    isInTray = false;
}

std::string ProcessManager::WideToUtf8(const std::wstring& str) {
    int size = WideCharToMultiByte(CP_UTF8, 0, str.c_str(), -1, NULL, 0, NULL, NULL);
    if (size == 0) return "";

    std::string result(size, 0);
    WideCharToMultiByte(CP_UTF8, 0, str.c_str(), -1, &result[0], size, NULL, NULL);
    result.pop_back();
    return result;
}

std::wstring ProcessManager::Utf8ToWide(const std::string& str) {
    int size = MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, NULL, 0);
    if (size == 0) return L"";

    std::wstring result(size, 0);
    MultiByteToWideChar(CP_UTF8, 0, str.c_str(), -1, &result[0], size);
    result.pop_back();
    return result;
}

int WINAPI WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow) {
    ProcessManager manager(hInstance);

    if (!manager.Initialize()) {
        MessageBox(NULL, L"Application is already running!", L"Error", MB_ICONERROR);
        return 1;
    }

    return manager.Run();
}