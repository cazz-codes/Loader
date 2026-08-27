// ============================================================================
// cazz - Redefine Loader | Main Entry Point
// ============================================================================

#define NOMINMAX
#include <Windows.h>
#include <winternl.h>
#include <algorithm>
#include <string>
#include <thread>
#include <chrono>
#include <iostream>
#include <vector>
#include <io.h>
#include <fcntl.h>
#include <TlHelp32.h>
#include <shlobj.h>
#include <fstream>
#include <intrin.h>
#include <atomic>
#include <iterator>
#include <cctype>
#include <algorithm>
#include <bcrypt.h>

void lockConsole(int cols, int rows);
void applyConsoleTheme();
void hardenProcess();


// ---------------------------------------------------------------------------
// cazz - Redefine Loader UI
// ---------------------------------------------------------------------------
static HANDLE g_hOut = GetStdHandle(STD_OUTPUT_HANDLE);

namespace U {
    const WORD WHITE  = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
    const WORD CYAN   = FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
    const WORD GREEN  = FOREGROUND_GREEN | FOREGROUND_INTENSITY;
    const WORD RED    = FOREGROUND_RED | FOREGROUND_INTENSITY;
    const WORD YELLOW = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_INTENSITY;
    const WORD GRAY   = FOREGROUND_INTENSITY;
}

void setCol(WORD c) { SetConsoleTextAttribute(g_hOut, c); }

void cput(const std::wstring& s)
{
    DWORD mode = 0;
    if (GetConsoleMode(g_hOut, &mode))
    {
        WriteConsoleW(g_hOut, s.c_str(), (DWORD)s.size(), nullptr, nullptr);
    }
    else
    {
        std::string u8;
        int n = WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0, nullptr, nullptr);
        u8.resize(n);
        WideCharToMultiByte(CP_UTF8, 0, s.c_str(), (int)s.size(), &u8[0], n, nullptr, nullptr);
        fwrite(u8.data(), 1, u8.size(), stdout);
        fflush(stdout);
    }
}

const int BOX_W = 68;

std::wstring bannerLines[] = {
    L"    ___  ______ ______ ____  __  __________ _    __",
    L"   /   |/_  __/_  __// __ \\/ / / /_  __/   |  / /",
    L"  / /| | / /   / /  / /_/ / / / / / / / /| | / / ",
    L" / ___ |/ /   / /  / _, _/ /_/ / / / / ___ |/ /___",
    L"/_/  |_/_/   /_/  /_/ |_|\\____/ /_/ /_/  |_/______/"
};

void boxTop()   { setCol(U::CYAN); cput(L"\u250C" + std::wstring(BOX_W, L'\u2500') + L"\u2510\n"); }
void boxMid()   { setCol(U::CYAN); cput(L"\u251C" + std::wstring(BOX_W, L'\u2500') + L"\u2524\n"); }
void boxBot()   { setCol(U::CYAN); cput(L"\u2514" + std::wstring(BOX_W, L'\u2500') + L"\u2518\n"); }

void boxRow(const std::wstring& content, WORD c = U::WHITE)
{
    setCol(c);
    std::wstring pad = content;
    if ((int)pad.size() < BOX_W) pad += std::wstring(BOX_W - (int)pad.size(), L' ');
    else pad = pad.substr(0, BOX_W);
    cput(L"\u2502" + pad + L"\u2502\n");
}

void boxCentered(const std::wstring& text, WORD c = U::WHITE)
{
    int l = (BOX_W - (int)text.size()) / 2;
    int r = BOX_W - (int)text.size() - l;
    setCol(c);
    cput(L"\u2502" + std::wstring(l, L' ') + text + std::wstring(r, L' ') + L"\u2502\n");
}

void typeCentered(const std::wstring& text, int delay, WORD c = U::YELLOW)
{
    int l = (BOX_W - (int)text.size()) / 2;
    int r = BOX_W - (int)text.size() - l;
    setCol(U::WHITE);
    cput(L"\u2502" + std::wstring(l, L' '));
    setCol(c);
    for (wchar_t ch : text)
    {
        cput(std::wstring(1, ch));
        std::this_thread::sleep_for(std::chrono::milliseconds(delay));
    }
    setCol(U::WHITE);
    cput(std::wstring(r, L' ') + L"\u2502\n");
}

void boxStatus(const std::wstring& tag, const std::wstring& label, const std::wstring& value, WORD valCol)
{
    std::wstring left = L" [" + tag + L"] " + label;
    int dots = BOX_W - (int)left.size() - (int)value.size() - 3;
    if (dots < 1) dots = 1;
    std::wstring line;
    setCol(U::WHITE);
    line += L"\u2502 " + left;
    setCol(U::GRAY);
    line += std::wstring(dots, L'.');
    setCol(valCol);
    line += L" " + value;
    setCol(U::WHITE);
    line += L" \u2502\n";
    cput(line);
}

std::wstring buildProgressLine(const std::wstring& label, int pct)
{
    const int BARW = 30;
    int filled = (int)(pct / 100.0 * BARW);
    std::wstring bar;
    for (int i = 0; i < BARW; ++i) bar += (i < filled) ? L'\u2588' : L'\u2591';
    std::wstring pctS = std::to_wstring(pct) + L"%";
    std::wstring left = L" [" + label + L"] ";
    int gap = BOX_W - (int)left.size() - (int)bar.size() - (int)pctS.size() - 2;
    if (gap < 1) gap = 1;
    std::wstring line = L"\u2502 " + left + bar + std::wstring(gap, L' ') + pctS + L" \u2502";
    return line;
}

void animateProgress(const std::wstring& label, int duration_ms)
{
    int steps = std::max(1, duration_ms / 35);
    for (int i = 0; i <= steps; ++i)
    {
        int pct = (int)(100.0 * i / steps);
        cput(L"\r" + buildProgressLine(label, pct));
        std::this_thread::sleep_for(std::chrono::milliseconds(35));
    }
    cput(L"\n");
}

DWORD findProcessId(const wchar_t* name)
{
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return 0;
    PROCESSENTRY32W pe{}; pe.dwSize = sizeof(pe);
    if (Process32FirstW(snap, &pe))
    {
        do
        {
            if (_wcsicmp(pe.szExeFile, name) == 0)
            {
                DWORD pid = pe.th32ProcessID;
                CloseHandle(snap);
                return pid;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return 0;
}

bool injectDllIntoProcess(DWORD pid, const wchar_t* dllPath)
{
    HANDLE hProc = OpenProcess(PROCESS_CREATE_THREAD | PROCESS_QUERY_INFORMATION | PROCESS_VM_OPERATION | PROCESS_VM_WRITE | PROCESS_VM_READ, FALSE, pid);
    if (!hProc) { boxStatus(L"FAIL", L"Injection", L"OPEN FAILED", U::RED); return false; }
    size_t bytes = (wcslen(dllPath) + 1) * sizeof(wchar_t);
    LPVOID remote = VirtualAllocEx(hProc, nullptr, bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!remote) { boxStatus(L"FAIL", L"Injection", L"ALLOC FAILED", U::RED); CloseHandle(hProc); return false; }
    if (!WriteProcessMemory(hProc, remote, dllPath, bytes, nullptr))
    {
        boxStatus(L"FAIL", L"Injection", L"WRITE FAILED", U::RED);
        VirtualFreeEx(hProc, remote, 0, MEM_RELEASE);
        CloseHandle(hProc);
        return false;
    }
    HMODULE hKernel = GetModuleHandleW(L"Kernel32.dll");
    FARPROC loadLib = GetProcAddress(hKernel, "LoadLibraryW");
    if (!loadLib) { boxStatus(L"FAIL", L"Injection", L"LOADLIB FAILED", U::RED); VirtualFreeEx(hProc, remote, 0, MEM_RELEASE); CloseHandle(hProc); return false; }
    HANDLE hThread = CreateRemoteThread(hProc, nullptr, 0, (LPTHREAD_START_ROUTINE)loadLib, remote, 0, nullptr);
    if (!hThread) { boxStatus(L"FAIL", L"Injection", L"THREAD FAILED", U::RED); VirtualFreeEx(hProc, remote, 0, MEM_RELEASE); CloseHandle(hProc); return false; }
    WaitForSingleObject(hThread, INFINITE);
    DWORD code = 1; GetExitCodeThread(hThread, &code);
    if (code == 0) { boxStatus(L"FAIL", L"Injection", L"LOADLIB=0", U::RED); CloseHandle(hThread); VirtualFreeEx(hProc, remote, 0, MEM_RELEASE); CloseHandle(hProc); return false; }
    CloseHandle(hThread);
    VirtualFreeEx(hProc, remote, 0, MEM_RELEASE);
    CloseHandle(hProc);
    return true;
}

bool injectDllWhenReady(const wchar_t* procName, const wchar_t* dllPath, int waitMs)
{
    DWORD pid = findProcessId(procName);
    if (pid)
    {
        boxStatus(L"OK", L"Process Found", procName, U::GREEN);
        injectDllIntoProcess(pid, dllPath);
        return true;
    }
    boxStatus(L"WARN", L"Emulator", L"NOT FOUND", U::YELLOW);
    return false;
}

std::string xorDecode(const unsigned char* data, size_t len, const char* key)
{
    std::string out;
    out.reserve(len);
    size_t klen = strlen(key);
    for (size_t i = 0; i < len; ++i)
        out += (char)(data[i] ^ key[i % klen]);
    return out;
}

std::wstring toWide(const std::string& s)
{
    std::wstring w(s.begin(), s.end());
    return w;
}

bool isDebuggerAttached()
{
    if (IsDebuggerPresent()) return true;

    BOOL remote = FALSE;
    if (CheckRemoteDebuggerPresent(GetCurrentProcess(), &remote) && remote) return true;

    HANDLE hThread = GetCurrentThread();
    CONTEXT ctx{};
    ctx.ContextFlags = CONTEXT_DEBUG_REGISTERS;
    if (GetThreadContext(hThread, &ctx))
    {
        if (ctx.Dr0 || ctx.Dr1 || ctx.Dr2 || ctx.Dr3) return true;
    }

    HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (ntdll)
    {
        typedef NTSTATUS (NTAPI *NtQIP_t)(HANDLE, ULONG, PVOID, ULONG, PULONG);
        auto pNtQIP = (NtQIP_t)GetProcAddress(ntdll, "NtQueryInformationProcess");
        if (pNtQIP)
        {
            ULONG_PTR debugPort = 0;
            if (pNtQIP(GetCurrentProcess(), 7, &debugPort, sizeof(debugPort), nullptr) == 0 && debugPort != 0)
                return true;
        }
    }

#ifdef _WIN64
    ULONG_PTR peb = (ULONG_PTR)__readgsqword(0x60);
    DWORD_PTR ntGlobalFlagOff = 0xBC;
#else
    ULONG_PTR peb = (ULONG_PTR)__readfsdword(0x30);
    DWORD_PTR ntGlobalFlagOff = 0x68;
#endif
    if (peb)
    {
        if (*(BYTE*)(peb + 0x02)) return true;
        if ((*(DWORD*)(peb + ntGlobalFlagOff)) & 0x70) return true;
    }

    return false;
}

std::string readFileText(const char* path);
std::string trimWs(const std::string& s);

std::string runCommand(const std::string& cmd)
{
    STARTUPINFOA si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    std::string mutableCmd = cmd;
    if (!CreateProcessA(nullptr, &mutableCmd[0], nullptr, nullptr, FALSE,
                        CREATE_NO_WINDOW, nullptr, nullptr, &si, &pi))
        return "launch failed";
    WaitForSingleObject(pi.hProcess, INFINITE);
    DWORD code = 0;
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    if (code != 0) return "exit code " + std::to_string(code);
    return "";
}

std::string downloadFile(const char* url, const char* outPath)
{
    std::string cmd = std::string("curl -sfL --retry 3 --retry-delay 1 --connect-timeout 15 -A \"Mozilla/5.0\" -o \"") + outPath + "\" \"" + url + "\"";
    std::string err = runCommand(cmd);
    if (!err.empty()) return "curl " + err;
    return "";
}

std::string fileSha256(const char* path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) return "";
    HMODULE hBcrypt = LoadLibraryA("bcrypt.dll");
    if (!hBcrypt) return "";

    typedef NTSTATUS(WINAPI* BCOpen)(BCRYPT_ALG_HANDLE*, LPCWSTR, LPCWSTR, ULONG);
    typedef NTSTATUS(WINAPI* BCCreate)(BCRYPT_ALG_HANDLE, BCRYPT_HASH_HANDLE*, PUCHAR, ULONG, PUCHAR, ULONG, ULONG);
    typedef NTSTATUS(WINAPI* BCHash)(BCRYPT_HASH_HANDLE, PUCHAR, ULONG, ULONG);
    typedef NTSTATUS(WINAPI* BCFinish)(BCRYPT_HASH_HANDLE, PUCHAR, ULONG, ULONG);
    typedef NTSTATUS(WINAPI* BCDestroy)(BCRYPT_HASH_HANDLE);
    typedef NTSTATUS(WINAPI* BCClose)(BCRYPT_ALG_HANDLE, ULONG);

    auto pOpen = (BCOpen)GetProcAddress(hBcrypt, "BCryptOpenAlgorithmProvider");
    auto pCreate = (BCCreate)GetProcAddress(hBcrypt, "BCryptCreateHash");
    auto pHash = (BCHash)GetProcAddress(hBcrypt, "BCryptHashData");
    auto pFinish = (BCFinish)GetProcAddress(hBcrypt, "BCryptFinishHash");
    auto pDestroy = (BCDestroy)GetProcAddress(hBcrypt, "BCryptDestroyHash");
    auto pClose = (BCClose)GetProcAddress(hBcrypt, "BCryptCloseAlgorithmProvider");
    if (!pOpen || !pCreate || !pHash || !pFinish || !pDestroy || !pClose)
    {
        FreeLibrary(hBcrypt);
        return "";
    }

    BCRYPT_ALG_HANDLE hAlg = nullptr;
    if (pOpen(&hAlg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0)
    {
        FreeLibrary(hBcrypt);
        return "";
    }
    BYTE obj[1024] = {};
    BCRYPT_HASH_HANDLE hHash = nullptr;
    if (pCreate(hAlg, &hHash, obj, sizeof(obj), nullptr, 0, 0) != 0)
    {
        pClose(hAlg, 0);
        FreeLibrary(hBcrypt);
        return "";
    }

    char buf[65536];
    while (f)
    {
        f.read(buf, sizeof(buf));
        std::streamsize n = f.gcount();
        if (n > 0) pHash(hHash, (PUCHAR)buf, (ULONG)n, 0);
    }
    BYTE digest[32] = {};
    NTSTATUS ok = pFinish(hHash, digest, sizeof(digest), 0);
    pDestroy(hHash);
    pClose(hAlg, 0);
    FreeLibrary(hBcrypt);
    if (ok != 0) return "";

    static const char hexc[] = "0123456789abcdef";
    std::string hex;
    for (int i = 0; i < 32; ++i)
    {
        hex += hexc[digest[i] >> 4];
        hex += hexc[digest[i] & 0xF];
    }
    return hex;
}

std::string base64Decode(const std::string& in)
{
    static const char tbl[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    int val = 0, bits = -8;
    for (char c : in)
    {
        if (c == '=') break;
        const char* p = strchr(tbl, c);
        if (!p) continue;
        val = (val << 6) + (int)(p - tbl);
        bits += 6;
        if (bits >= 0)
        {
            out += (char)((val >> bits) & 0xFF);
            bits -= 8;
        }
    }
    return out;
}

static const unsigned char gPubKey[] = {
0x52, 0x53, 0x41, 0x31, 0x00, 0x08, 0x00, 0x00, 0x03, 0x00, 0x00, 0x00,
0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
0x01, 0x00, 0x01, 0xB2, 0x20, 0xDC, 0x56, 0x1F, 0xA2, 0xBB, 0xBE, 0x32,
0x0A, 0xD6, 0x7E, 0x76, 0x01, 0x28, 0x66, 0xA9, 0xB3, 0x0C, 0x3F, 0x35,
0xD1, 0xBF, 0x3B, 0xCD, 0xC0, 0x69, 0xC9, 0x43, 0xA4, 0x45, 0xA5, 0x87,
0x82, 0x39, 0x20, 0x5C, 0x13, 0x0F, 0xD0, 0xB8, 0x9E, 0x7B, 0xAC, 0x66,
0xFB, 0x10, 0x81, 0x0F, 0x53, 0x78, 0xE9, 0x06, 0xCC, 0xC1, 0x3E, 0x92,
0x0D, 0xC2, 0x09, 0xB5, 0xA4, 0x48, 0x46, 0x50, 0xE5, 0xC7, 0x84, 0xF8,
0xE3, 0x4D, 0xD1, 0x0B, 0xD6, 0xD9, 0x75, 0x71, 0x58, 0xC0, 0xE7, 0x34,
0x34, 0x84, 0xEA, 0x7A, 0xE9, 0x17, 0x53, 0xE2, 0x91, 0xD2, 0xDB, 0xFB,
0xDA, 0x00, 0x0E, 0x43, 0xC3, 0xC5, 0xDE, 0x16, 0xFC, 0xBC, 0xE3, 0x4E,
0x7C, 0x1F, 0x6D, 0xF1, 0x50, 0x98, 0xF9, 0xC5, 0x4C, 0x6F, 0x96, 0x51,
0x4E, 0x2A, 0xD4, 0x2B, 0x58, 0x61, 0xF5, 0x92, 0xCD, 0x65, 0x1A, 0xE3,
0x95, 0xF8, 0xCB, 0xF6, 0x1B, 0x8A, 0x2A, 0x0B, 0x8E, 0x67, 0xBD, 0xD8,
0xF6, 0xCE, 0x17, 0xC0, 0xE4, 0x50, 0x1B, 0xBB, 0x22, 0xFF, 0x08, 0x18,
0x96, 0xA9, 0x42, 0xF9, 0x3F, 0x56, 0x9B, 0x75, 0x9C, 0xFA, 0x53, 0x1D,
0x14, 0x12, 0x2E, 0xAA, 0x5E, 0x17, 0xBB, 0x95, 0xE5, 0x46, 0x85, 0x97,
0xCC, 0x5C, 0x67, 0xBF, 0xFB, 0x94, 0x36, 0x24, 0x7A, 0x73, 0xAA, 0x27,
0x08, 0x67, 0x2B, 0x8A, 0xD5, 0x5E, 0xF2, 0x95, 0xB9, 0xC2, 0x64, 0x2F,
0xDF, 0xCF, 0xBD, 0xA1, 0x83, 0x11, 0xF7, 0x22, 0x63, 0x0D, 0x25, 0x8F,
0x9E, 0xDD, 0xC1, 0xC5, 0xB6, 0x26, 0x78, 0x3D, 0x5E, 0xFE, 0xBF, 0x0F,
0xA1, 0x9C, 0x1A, 0x47, 0x1F, 0x17, 0x4E, 0x66, 0x99, 0x2B, 0x3B, 0xD0,
0xFB, 0xA1, 0x90, 0x1D, 0x96, 0xBB, 0x4D, 0x57, 0x5C, 0x62, 0x13, 0xF4,
0xE1, 0x7D, 0x03, 0x01, 0x75, 0x43, 0x2D,
};
static const size_t gPubKeyLen = sizeof(gPubKey);

bool verifySignature(const std::string& digestHex, const std::string& sigB64)
{
    std::string sig = base64Decode(sigB64);
    std::string digestBin;
    for (size_t i = 0; i + 1 < digestHex.size(); i += 2)
    {
        unsigned int byte = 0;
        sscanf(digestHex.substr(i, 2).c_str(), "%2x", &byte);
        digestBin += (char)byte;
    }
    if (digestBin.size() != 32 || sig.empty()) return false;

    HMODULE hBcrypt = LoadLibraryA("bcrypt.dll");
    if (!hBcrypt) return false;

    typedef NTSTATUS(WINAPI* BCOpen)(BCRYPT_ALG_HANDLE*, LPCWSTR, LPCWSTR, ULONG);
    typedef NTSTATUS(WINAPI* BCImport)(BCRYPT_ALG_HANDLE, BCRYPT_KEY_HANDLE, LPCWSTR, BCRYPT_KEY_HANDLE*, PUCHAR, ULONG, ULONG);
    typedef NTSTATUS(WINAPI* BCVerify)(BCRYPT_KEY_HANDLE, PVOID, PUCHAR, ULONG, PUCHAR, ULONG, ULONG);
    typedef NTSTATUS(WINAPI* BCDestroyKey)(BCRYPT_KEY_HANDLE);
    typedef NTSTATUS(WINAPI* BCClose)(BCRYPT_ALG_HANDLE, ULONG);

    auto pOpen = (BCOpen)GetProcAddress(hBcrypt, "BCryptOpenAlgorithmProvider");
    auto pImport = (BCImport)GetProcAddress(hBcrypt, "BCryptImportKeyPair");
    auto pVerify = (BCVerify)GetProcAddress(hBcrypt, "BCryptVerifySignature");
    auto pDestroyKey = (BCDestroyKey)GetProcAddress(hBcrypt, "BCryptDestroyKey");
    auto pClose = (BCClose)GetProcAddress(hBcrypt, "BCryptCloseAlgorithmProvider");
    if (!pOpen || !pImport || !pVerify || !pDestroyKey || !pClose)
    {
        FreeLibrary(hBcrypt);
        return false;
    }

    BCRYPT_ALG_HANDLE hAlg = nullptr;
    bool ok = false;
    BCRYPT_KEY_HANDLE hKey = nullptr;
    if (pOpen(&hAlg, BCRYPT_RSA_ALGORITHM, nullptr, 0) == 0)
    {
        if (pImport(hAlg, nullptr, BCRYPT_RSAPUBLIC_BLOB, &hKey, (PUCHAR)gPubKey, (ULONG)gPubKeyLen, 0) == 0)
        {
            BCRYPT_PKCS1_PADDING_INFO padInfo{};
            padInfo.pszAlgId = BCRYPT_SHA256_ALGORITHM;
            NTSTATUS ver = pVerify(hKey, &padInfo,
                (PUCHAR)digestBin.data(), (ULONG)digestBin.size(),
                (PUCHAR)sig.data(), (ULONG)sig.size(), BCRYPT_PAD_PKCS1);
            ok = (ver == 0);
            pDestroyKey(hKey);
        }
        pClose(hAlg, 0);
    }
    FreeLibrary(hBcrypt);
    return ok;
}

bool fileExistsA(const char* p)
{
    DWORD a = GetFileAttributesA(p);
    return a != INVALID_FILE_ATTRIBUTES;
}

std::string readFileText(const char* path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) return "";
    std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    return s;
}

bool writeFileText(const char* path, const std::string& text)
{
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f.write(text.data(), (std::streamsize)text.size());
    f.flush();
    return (bool)f;
}

std::string trimWs(const std::string& s)
{
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

bool isValidPeFile(const char* path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) return false;
    f.seekg(0, std::ios::end);
    std::streamoff sz = f.tellg();
    if (sz < 0x100) return false;
    f.seekg(0, std::ios::beg);
    unsigned char hdr[2] = {};
    f.read((char*)hdr, 2);
    if (hdr[0] != 'M' || hdr[1] != 'Z') return false;

    unsigned long e_lfanew = 0;
    f.seekg(0x3C, std::ios::beg);
    f.read((char*)&e_lfanew, 4);
    if (e_lfanew == 0 || (long)e_lfanew + 4 > sz) return false;

    f.seekg(e_lfanew, std::ios::beg);
    unsigned long sig = 0;
    f.read((char*)&sig, 4);
    if (sig != 0x00004550) return false; // "PE\0\0"

    unsigned short machine = 0;
    f.seekg(e_lfanew + 4, std::ios::beg);
    f.read((char*)&machine, 2);
#ifdef _WIN64
    return machine == 0x8664;
#else
    return machine == 0x014c;
#endif
}

int main()
{
    if (isDebuggerAttached())
    {
        std::this_thread::sleep_for(std::chrono::seconds(2));
        ExitProcess(0);
    }

    hardenProcess();
    lockConsole(74, 28);
    SetConsoleTitleA("Redefine");
    applyConsoleTheme();

    boxTop();
    for (auto& l : bannerLines) boxCentered(l, U::CYAN);
    boxRow(L"");
    typeCentered(L" WELCOME TO REDEFINE PRIVATE LOADER ", 18, U::YELLOW);
    boxMid();

    boxRow(L" [ SYSTEM ]", U::GRAY);
    boxStatus(L"OK", L"Anti-Debug Protection", L"ACTIVE", U::GREEN);
    boxStatus(L"OK", L"Process Hardening", L"ACTIVE", U::GREEN);
    boxMid();

    boxRow(L" [ MODULES ]", U::GRAY);

    static const unsigned char encUrl[] = {
        0x23, 0x45, 0x1A, 0x17, 0x33, 0x6A, 0x5D, 0x40, 0x13, 0x0C, 0x17, 0x1C, 0x47, 0x52, 0x1C, 0x55,
        0x24, 0x5C, 0x41, 0x2A, 0x21, 0x22, 0x11, 0x00, 0x24, 0x0A, 0x0F, 0x1B, 0x51, 0x42, 0x06, 0x19,
        0x2F, 0x5D, 0x02, 0x48, 0x32, 0x35, 0x1E, 0x0A, 0x15, 0x16, 0x06, 0x07, 0x1D, 0x5C, 0x53, 0x42,
        0x2E, 0x42, 0x1A, 0x48, 0x24, 0x3F, 0x05, 0x01, 0x18, 0x0A, 0x02, 0x10, 0x1D, 0x71, 0x5B, 0x5B,
        0x0C, 0x44, 0x0F, 0x15, 0x24, 0x7E, 0x21, 0x06, 0x18, 0x00, 0x0D, 0x00, 0x17, 0x02, 0x70, 0x13,
        0x79, 0x73, 0x40, 0x03, 0x2C, 0x3C
    };
    static const unsigned char encDll[] = {
        0x08, 0x0B, 0x32, 0x30, 0x29, 0x3E, 0x16, 0x00, 0x03, 0x16, 0x3F, 0x20, 0x57,
        0x5D, 0x42, 0x6A, 0x08, 0x5D, 0x07, 0x02, 0x2E, 0x24, 0x5C, 0x0B, 0x18, 0x09
    };
    static const unsigned char encProc[] = {
        0x03, 0x75, 0x43, 0x37, 0x2C, 0x31, 0x0B, 0x0A, 0x06, 0x4B, 0x06, 0x0C, 0x57
    };
    static const unsigned char encManifest[] = {
        0x23, 0x45, 0x1A, 0x17, 0x33, 0x6A, 0x5D, 0x40, 0x06, 0x04, 0x14, 0x5A, 0x55, 0x59, 0x46, 0x5E,
        0x3E, 0x53, 0x1B, 0x14, 0x25, 0x22, 0x11, 0x00, 0x1A, 0x11, 0x06, 0x1A, 0x46, 0x1E, 0x51, 0x59,
        0x26, 0x1E, 0x23, 0x06, 0x32, 0x33, 0x1D, 0x3F, 0x1B, 0x09, 0x0C, 0x17, 0x40, 0x04, 0x1D, 0x52,
        0x27, 0x5D, 0x41, 0x0A, 0x21, 0x39, 0x1C, 0x40, 0x19, 0x04, 0x0D, 0x1D, 0x54, 0x55, 0x41, 0x42,
        0x65, 0x45, 0x16, 0x13
    };
    static const char key[] = "K1ng@Protect2026";

    std::string dllUrl = xorDecode(encUrl, sizeof(encUrl), key);
    std::string manifestUrl = xorDecode(encManifest, sizeof(encManifest), key);
    std::string dllPathA = xorDecode(encDll, sizeof(encDll), key);
    std::string procA = xorDecode(encProc, sizeof(encProc), key);
    std::wstring dllPathW = toWide(dllPathA);
    std::wstring procW = toWide(procA);

    boxStatus(L"...", L"Cheat Module", L"CHECKING UPDATE", U::YELLOW);

    char tmp[MAX_PATH];
    GetTempPathA(MAX_PATH, tmp);
    std::string manifestPath = std::string(tmp) + "ag_manifest.txt";
    std::string expectedDigest;
    bool manifestVerified = false;
    std::string failReason;
    DeleteFileA(manifestPath.c_str());
    std::string dlErr = downloadFile(manifestUrl.c_str(), manifestPath.c_str());
    if (dlErr.empty())
    {
        std::string manifest = trimWs(readFileText(manifestPath.c_str()));
        size_t nl = manifest.find('\n');
        if (nl == std::string::npos)
        {
            failReason = "manifest format";
        }
        else
        {
            std::string digestHex = trimWs(manifest.substr(0, nl));
            std::string sigB64 = trimWs(manifest.substr(nl + 1));
            if (digestHex.size() != 64)
            {
                failReason = "digest len " + std::to_string((int)digestHex.size());
            }
            else if (!verifySignature(digestHex, sigB64))
            {
                failReason = "signature mismatch";
            }
            else
            {
                expectedDigest = digestHex;
                manifestVerified = true;
            }
        }
    }
    else
    {
        failReason = "download: " + dlErr;
    }
    DeleteFileA(manifestPath.c_str());

    if (!manifestVerified)
    {
        boxStatus(L"WARN", L"Signature", L"VERIFY FAILED", U::RED);
        boxStatus(L"WARN", L"Reason", toWide(failReason), U::YELLOW);
        boxStatus(L"WARN", L"Cheat Module", L"BLOCKED", U::RED);
        boxBot();
        std::this_thread::sleep_for(std::chrono::seconds(5));
        ExitProcess(1);
    }

    std::string localDigest = fileSha256(dllPathA.c_str());
    bool needDownload = (localDigest != expectedDigest);

    if (needDownload)
    {
        std::string tmpPathA = dllPathA + ".tmp";
        std::string dlErr = downloadFile(dllUrl.c_str(), tmpPathA.c_str());
        animateProgress(L" Downloading Cheat Module ", 2200);

        if (dlErr.empty())
        {
            std::string gotDigest = fileSha256(tmpPathA.c_str());
            if (gotDigest != expectedDigest)
                dlErr = "hash mismatch";
        }

        if (dlErr.empty())
        {
            DeleteFileA(dllPathA.c_str());
            MoveFileA(tmpPathA.c_str(), dllPathA.c_str());
            boxStatus(L"OK", L"Cheat Module", L"DOWNLOADED", U::GREEN);
        }
        else
        {
            DeleteFileA(tmpPathA.c_str());
            boxStatus(L"FAIL", L"Download", toWide(dlErr), U::RED);
            boxBot();
            std::this_thread::sleep_for(std::chrono::seconds(5));
            ExitProcess(1);
        }
    }
    else
    {
        boxStatus(L"OK", L"Cheat Module", L"UP TO DATE", U::GREEN);
    }
    boxMid();

    boxRow(L" [ INJECTOR ]", U::GRAY);
    bool ok = injectDllWhenReady(procW.c_str(), dllPathW.c_str(), 0);
    if (ok) boxStatus(L"OK", L"Injection", L"SUCCESS", U::GREEN); else boxStatus(L"FAIL", L"Injection", L"FAILED", U::RED);
    boxRow(L"");
    typeCentered(L" Enjoy Baby ! ", 30, U::GREEN);
    boxBot();

    std::this_thread::sleep_for(std::chrono::seconds(5));
    ExitProcess(0);
}

void hardenProcess()
{
    HMODULE k32 = GetModuleHandleW(L"kernel32.dll");
    if (!k32) return;

    auto pSetProcessMitigationPolicy = (decltype(&SetProcessMitigationPolicy))GetProcAddress(k32, "SetProcessMitigationPolicy");
    if (pSetProcessMitigationPolicy)
    {
        PROCESS_MITIGATION_DYNAMIC_CODE_POLICY dcp{};
        dcp.ProhibitDynamicCode = 1;
        dcp.AllowThreadOptOut = 0;
        dcp.AllowRemoteDowngrade = 0;
        pSetProcessMitigationPolicy(ProcessDynamicCodePolicy, &dcp, sizeof(dcp));

        PROCESS_MITIGATION_IMAGE_LOAD_POLICY ilp{};
        ilp.NoRemoteImages = 1;
        ilp.NoLowMandatoryLabelImages = 1;
        ilp.PreferSystem32Images = 1;
        pSetProcessMitigationPolicy(ProcessImageLoadPolicy, &ilp, sizeof(ilp));

        PROCESS_MITIGATION_EXTENSION_POINT_DISABLE_POLICY ep{};
        ep.DisableExtensionPoints = 1;
        pSetProcessMitigationPolicy(ProcessExtensionPointDisablePolicy, &ep, sizeof(ep));
        struct BIN_SIG { DWORD MicrosoftSignedOnly:1; DWORD StoreSignedOnly:1; DWORD MitigationOptIn:1; };
        BIN_SIG sig{}; sig.MicrosoftSignedOnly = 1; pSetProcessMitigationPolicy((PROCESS_MITIGATION_POLICY)8, &sig, sizeof(sig));

        struct STRICT_HANDLE { DWORD RaiseExceptionOnInvalidHandle:1; DWORD HandleTypeRules:1; };
        STRICT_HANDLE sh{}; sh.RaiseExceptionOnInvalidHandle = 1; pSetProcessMitigationPolicy((PROCESS_MITIGATION_POLICY)3, &sh, sizeof(sh));

        struct CFG_POLICY { DWORD EnableControlFlowGuard:1; DWORD EnableExportSuppression:1; DWORD StrictMode:1; };
        CFG_POLICY cfg{}; cfg.EnableControlFlowGuard = 1; cfg.StrictMode = 1; pSetProcessMitigationPolicy((PROCESS_MITIGATION_POLICY)7, &cfg, sizeof(cfg));

        struct SEHOP_POLICY { DWORD EnableSehop:1; };
        SEHOP_POLICY seh{}; seh.EnableSehop = 1; pSetProcessMitigationPolicy((PROCESS_MITIGATION_POLICY)18, &seh, sizeof(seh));
    }

    typedef BOOL (WINAPI *SetDefaultDllDirectories_t)(DWORD);
    auto pSetDefaultDllDirectories = (SetDefaultDllDirectories_t)GetProcAddress(k32, "SetDefaultDllDirectories");
    if (pSetDefaultDllDirectories)
    {
        pSetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_SYSTEM32 | LOAD_LIBRARY_SEARCH_APPLICATION_DIR);
    }

    typedef BOOL (WINAPI *SetDllDirectoryW_t)(LPCWSTR);
    auto pSetDllDirectoryW = (SetDllDirectoryW_t)GetProcAddress(k32, "SetDllDirectoryW");
    if (pSetDllDirectoryW)
    {
        pSetDllDirectoryW(L"");
    }
}

void applyConsoleTheme()
{
    SetConsoleOutputCP(CP_UTF8);
    CONSOLE_SCREEN_BUFFER_INFOEX ex{};
    ex.cbSize = sizeof(ex);
    if (GetConsoleScreenBufferInfoEx(g_hOut, &ex))
    {
        ex.ColorTable[0] = RGB(10, 10, 14);
        ex.ColorTable[3] = RGB(80, 220, 255);
        ex.ColorTable[10] = RGB(90, 255, 140);
        ex.ColorTable[12] = RGB(255, 90, 90);
        ex.ColorTable[14] = RGB(255, 240, 120);
        ex.ColorTable[15] = RGB(235, 235, 245);
        ex.wAttributes = FOREGROUND_RED | FOREGROUND_GREEN | FOREGROUND_BLUE | FOREGROUND_INTENSITY;
        SetConsoleScreenBufferInfoEx(g_hOut, &ex);

        DWORD cells = static_cast<DWORD>(ex.dwSize.X) * static_cast<DWORD>(ex.dwSize.Y);
        COORD origin{ 0, 0 };
        DWORD written = 0;
        FillConsoleOutputCharacterA(g_hOut, ' ', cells, origin, &written);
        FillConsoleOutputAttribute(g_hOut, ex.wAttributes, cells, origin, &written);
        SetConsoleCursorPosition(g_hOut, origin);
        SetConsoleTextAttribute(g_hOut, ex.wAttributes);
    }
}
void lockConsole(int cols, int rows)
{
    HWND hWnd = GetConsoleWindow();
    HANDLE hOut = g_hOut;

    LONG style = GetWindowLong(hWnd, GWL_STYLE);
    style &= ~(WS_SIZEBOX | WS_MAXIMIZEBOX | WS_MINIMIZEBOX | WS_SYSMENU);
    SetWindowLong(hWnd, GWL_STYLE, style);
    SetWindowPos(hWnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    HMENU hMenu = GetSystemMenu(hWnd, FALSE);
    if (hMenu)
    {
        DeleteMenu(hMenu, SC_SIZE, MF_BYCOMMAND);
        DeleteMenu(hMenu, SC_MAXIMIZE, MF_BYCOMMAND);
        DeleteMenu(hMenu, SC_MINIMIZE, MF_BYCOMMAND);
        DeleteMenu(hMenu, SC_CLOSE, MF_BYCOMMAND);
        DrawMenuBar(hWnd);
    }

    COORD maxWin = GetLargestConsoleWindowSize(hOut);
    cols = (int)std::min<int>(cols, maxWin.X);
    rows = (int)std::min<int>(rows, maxWin.Y);
    COORD target = { (SHORT)cols, (SHORT)rows };
    SMALL_RECT tiny = { 0, 0, 0, 0 };
    SetConsoleWindowInfo(hOut, TRUE, &tiny);
    SetConsoleScreenBufferSize(hOut, target);
    SMALL_RECT rect = { 0, 0, (SHORT)(cols - 1), (SHORT)(rows - 1) };
    SetConsoleWindowInfo(hOut, TRUE, &rect);
    ShowScrollBar(hWnd, SB_BOTH, FALSE);
}
