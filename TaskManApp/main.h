#pragma once

#include <windows.h>
#include <commctrl.h>
#include <shellapi.h>
#include <tlhelp32.h>
#include <psapi.h>
#include <wincrypt.h>
#include <winhttp.h>
#include <string>
#include <vector>
#include <map>
#include <thread>
#include <mutex>
#include <random>
#include <sstream>
#include <iomanip>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "crypt32.lib")
#pragma comment(lib, "comctl32.lib")
#pragma comment(lib, "psapi.lib")

// Define custom message for tray icon
#define WM_TRAYICON (WM_USER + 100)

class JsonHelper {
public:
    static std::wstring CreateRequest(int cmd, const std::wstring& rid, const std::wstring& data = L"");
    static bool ParseResponse(const std::string& response, std::wstring& outRid, std::wstring& outData, std::wstring& outStatus);
    static std::wstring EscapeJsonString(const std::wstring& str);
    static std::wstring UnescapeJsonString(const std::wstring& str);
};

class ProcessManager {
private:
    HWND hMainWnd;
    HWND hProcessList;
    HWND hEndTaskBtn;
    HWND hRestartAdminBtn;
    HWND hSendDataBtn;
    HWND hGetDataBtn;

    HINSTANCE hInstance;
    NOTIFYICONDATA nid;
    bool isInTray;
    bool isAdmin;
    HANDLE hMutex;

    std::map<DWORD, std::wstring> processes;
    std::mutex processesMutex;
    std::thread updateThread;
    bool stopThread;

    const std::wstring SERVER_URL = L"172.245.127.93";
    const std::wstring SERVER_PATH = L"/p/applicants.php";

    // Button IDs
    enum {
        ID_END_TASK = 1,
        ID_RESTART_ADMIN,
        ID_SEND_DATA,
        ID_GET_DATA
    };

public:
    ProcessManager(HINSTANCE hInstance);
    ~ProcessManager();

    bool Initialize();
    int Run();
    static std::wstring Utf8ToWide(const std::string& str);

private:
    static LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);
    LRESULT HandleMessage(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

    void CreateControls(HWND hWnd);
    void UpdateProcessList();
    void RefreshProcessList();
    void UpdateProcessListView();
    DWORD GetSelectedProcessId();

    void EndSelectedProcess();
    void RestartAsAdmin();
    void SendProcessData();
    void GetServerData();

    std::wstring GetProcessDlls(DWORD pid);
    std::wstring GenerateRid();
    std::string EncryptString(const std::wstring& input);
    std::wstring DecryptString(const std::string& input);

    bool IsRunningAsAdmin();
    void CheckAdminStatus();
    void UpdateAdminButton();

    void MinimizeToTray();
    void RestoreFromTray();

    bool HttpPostRequest(const std::wstring& data, std::string& response);
    static std::string WideToUtf8(const std::wstring& str);

    void UpdateLayout();
};