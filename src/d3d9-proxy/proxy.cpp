#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <d3d9.h>

#include <atomic>
#include <cstdio>
#include <cstring>
#include <cwchar>
#include "file-identity.h"

#if !defined(_WIN32) || !(defined(_M_IX86) || defined(__i386__))
#error The EidolonVR D3D9 proxy requires an x86 target.
#endif
static_assert(sizeof(void*) == 4, "The proxy requires 32-bit pointers.");

namespace {

struct Dispatch {
    decltype(&Direct3DCreate9) create9;
    decltype(&D3DPERF_BeginEvent) beginEvent;
    decltype(&D3DPERF_EndEvent) endEvent;
    decltype(&D3DPERF_SetOptions) setOptions;
};

INIT_ONCE initOnce = INIT_ONCE_STATIC_INIT;
std::atomic<bool> initialized{false};
Dispatch dispatch{};

constexpr ULONGLONG supportedImageSize = 46'702'400;
// Steam build 489887, UDK.exe.
constexpr UCHAR supportedImageHash[] = {
    0xAB, 0x62, 0xD7, 0x99, 0x76, 0x86, 0x2D, 0xCB,
    0xEB, 0x3E, 0xFF, 0x21, 0x88, 0xA1, 0x54, 0x8D,
    0x6C, 0x09, 0xF8, 0xB5, 0x9F, 0x91, 0x13, 0x61,
    0x60, 0x9D, 0x7D, 0x74, 0x5F, 0x56, 0x87, 0xE5,
};

enum class BuildStatus { unavailable, unsupportedHost, fingerprintMismatch, verified };
BuildStatus hostBuild = BuildStatus::unavailable;

bool HashExecutable(HANDLE image, UCHAR (&digest)[32]) noexcept {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM,
                                                    MS_PRIMITIVE_PROVIDER, 0))) {
        return false;
    }

    BCRYPT_HASH_HANDLE hash = nullptr;
    bool ok = BCRYPT_SUCCESS(BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0));
    UCHAR bytes[16 * 1024];
    ULONGLONG remaining = supportedImageSize;
    while (ok && remaining != 0) {
        const DWORD request = remaining < sizeof(bytes) ? static_cast<DWORD>(remaining) : sizeof(bytes);
        DWORD received = 0;
        ok = ReadFile(image, bytes, request, &received, nullptr) && received == request &&
             BCRYPT_SUCCESS(BCryptHashData(hash, bytes, received, 0));
        remaining -= request;
    }
    ok = ok && BCRYPT_SUCCESS(BCryptFinishHash(hash, digest, sizeof(digest), 0));
    if (hash) {
        BCryptDestroyHash(hash);
    }
    BCryptCloseAlgorithmProvider(algorithm, 0);
    return ok;
}

BuildStatus VerifyHostBuild() noexcept {
    wchar_t path[MAX_PATH];
    const DWORD length = GetModuleFileNameW(nullptr, path, _countof(path));
    if (length == 0 || length >= _countof(path)) {
        return BuildStatus::unavailable;
    }
    const wchar_t* name = std::wcsrchr(path, L'\\');
    if (name == nullptr || CompareStringOrdinal(name + 1, -1, L"UDK.exe", -1, TRUE) != CSTR_EQUAL) {
        return BuildStatus::unsupportedHost;
    }

    const HANDLE image = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                     FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
    if (image == INVALID_HANDLE_VALUE) {
        return BuildStatus::unavailable;
    }
    LARGE_INTEGER size{};
    UCHAR digest[32];
    BuildStatus result = BuildStatus::unavailable;
    if (GetFileSizeEx(image, &size)) {
        if (size.QuadPart != static_cast<LONGLONG>(supportedImageSize)) {
            result = BuildStatus::fingerprintMismatch;
        } else if (HashExecutable(image, digest)) {
            result = std::memcmp(digest, supportedImageHash, sizeof(digest)) == 0
                         ? BuildStatus::verified
                         : BuildStatus::fingerprintMismatch;
        }
    }
    CloseHandle(image);
    return result;
}

// Call-local evidence. Only the existing opt-in log consumes it.
struct InitReport {
    wchar_t requested[MAX_PATH]{};
    wchar_t actual[MAX_PATH]{};
    const char* step = nullptr;
    DWORD result = 0;
    DWORD error = 0;
    bool hasError = false;
    DWORD fallbackReason = 0;
    HMODULE proxy = nullptr;
    HMODULE system = nullptr;

    void Condition(const char* name, DWORD value) noexcept {
        step = name;
        result = value;
    }
    void ApiFailure(const char* name, DWORD value, DWORD lastError) noexcept {
        Condition(name, value);
        error = lastError;
        hasError = true;
    }
};

bool VerifiedSystemPath(InitReport& report) noexcept {
    const int comparison = CompareStringOrdinal(report.requested, -1, report.actual, -1, TRUE);
    if (comparison == CSTR_EQUAL) return true;
    if (comparison == 0) {
        report.ApiFailure("CompareStringOrdinal", 0, GetLastError());
        return false;
    }
    const auto identity = eidolonvr::CompareFileIdentity(report.requested, report.actual);
    if (identity.failedOperation) {
        report.ApiFailure(identity.failedOperation, 0, identity.error);
    } else if (!identity.equal) {
        report.Condition("requested and actual file identity equal", FALSE);
    }
    return identity.equal;
}

HMODULE LoadSystemD3D9(InitReport& report) noexcept {
    auto& path = report.requested;
    UINT length = GetSystemWow64DirectoryW(path, _countof(path));
    if (length == 0) {
        const DWORD error = GetLastError();
        if (error != ERROR_CALL_NOT_IMPLEMENTED) {
            report.ApiFailure("GetSystemWow64DirectoryW", 0, error);
            path[0] = L'\0';
            return nullptr;
        }
        report.fallbackReason = error;
        length = GetSystemDirectoryW(path, _countof(path));
        if (length == 0) {
            report.ApiFailure("GetSystemDirectoryW", 0, GetLastError());
            path[0] = L'\0';
            return nullptr;
        }
    }
    constexpr wchar_t dllName[] = L"\\d3d9.dll";
    if (length >= _countof(path) || _countof(dllName) > _countof(path) - length) {
        report.Condition("system path capacity (directory length)", length);
        if (length >= _countof(path)) path[0] = L'\0';
        return nullptr;
    }
    std::memcpy(path + length, dllName, sizeof(dllName));

    auto& proxy = report.proxy;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                            GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&dispatch), &proxy)) {
        report.ApiFailure("GetModuleHandleExW(proxy address)", 0, GetLastError());
        return nullptr;
    }
    const HMODULE system = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!system) {
        report.ApiFailure("LoadLibraryExW(system path)", 0, GetLastError());
        return nullptr;
    }
    report.system = system;

    auto& actual = report.actual;
    const DWORD actualLength = GetModuleFileNameW(system, actual, _countof(actual));
    const DWORD pathError = (actualLength == 0 || actualLength >= _countof(actual)) ? GetLastError() : 0;
    HMODULE pinned = nullptr;
    // System COM interfaces can outlive a dynamic caller's reference to the proxy.
    if (actualLength == 0 || actualLength >= _countof(actual)) {
        report.ApiFailure("GetModuleFileNameW(system)", actualLength, pathError);
        actual[actualLength == 0 ? 0 : _countof(actual) - 1] = L'\0';
    } else if (system == proxy) {
        report.Condition("system handle distinct from proxy", FALSE);
    } else if (VerifiedSystemPath(report) &&
               !GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_PIN,
                                   reinterpret_cast<LPCWSTR>(system), &pinned)) {
        report.ApiFailure("GetModuleHandleExW(pin system)", 0, GetLastError());
        pinned = nullptr;
    }
    FreeLibrary(system);
    return pinned;
}

template <typename Function>
Function Resolve(HMODULE module, const char* name, InitReport& report) noexcept {
    // Function comes from the corresponding D3D9 header declaration.
    const FARPROC address = GetProcAddress(module, name);
    if (!address) {
        const DWORD error = GetLastError();
        if (!report.step) report.ApiFailure(name, 0, error); // GetProcAddress export name
    }
#ifdef _MSC_VER
#pragma warning(suppress : 4191)
#endif
    return reinterpret_cast<Function>(address);
}

const char* BuildStatusName(BuildStatus status) noexcept {
    switch (status) {
    case BuildStatus::verified: return "verified";
    case BuildStatus::unsupportedHost: return "unsupported-host";
    case BuildStatus::fingerprintMismatch: return "fingerprint-mismatch";
    default: return "unavailable";
    }
}

bool IsLocalLogPath(wchar_t (&path)[MAX_PATH], DWORD length) noexcept {
    if (length < 8 || length >= _countof(path) || path[1] != L':' || path[2] != L'\\' ||
        std::wcspbrk(path + 3, L":/") != nullptr ||
        CompareStringOrdinal(path + length - 4, -1, L".log", -1, TRUE) != CSTR_EQUAL) {
        return false;
    }
    const wchar_t root[] = {path[0], L':', L'\\', L'\0'};
    if (GetDriveTypeW(root) != DRIVE_FIXED) {
        return false;
    }
    wchar_t full[MAX_PATH];
    if (GetFullPathNameW(path, _countof(full), full, nullptr) != length || std::wcscmp(path, full) != 0) {
        return false;
    }

    for (wchar_t* part = path + 3; *part; ++part) {
        if (*part == L'\\') {
            *part = L'\0';
            const DWORD attributes = GetFileAttributesW(path);
            *part = L'\\';
            if (attributes == INVALID_FILE_ATTRIBUTES || !(attributes & FILE_ATTRIBUTE_DIRECTORY) ||
                (attributes & FILE_ATTRIBUTE_REPARSE_POINT)) {
                return false;
            }
        }
    }
    return true;
}

void WriteDiagnostics(const InitReport& report) noexcept {
    wchar_t path[MAX_PATH];
    const DWORD length = GetEnvironmentVariableW(L"EIDOLONVR_D3D9_DIAGNOSTICS", path, _countof(path));
    if (!IsLocalLogPath(path, length)) {
        return;
    }

    const HANDLE log = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_NEW,
                                   FILE_ATTRIBUTE_NORMAL, nullptr);
    if (log == INVALID_HANDLE_VALUE) {
        return;
    }
    const bool ready = dispatch.create9 && dispatch.beginEvent && dispatch.endEvent && dispatch.setOptions;
    char record[128];
    const int size = std::snprintf(record, sizeof(record), "system=%s\nbuild=%s\nmode=pass-through\n",
                                   ready ? "ready" : "unavailable", BuildStatusName(hostBuild));
    if (size > 0 && size < static_cast<int>(sizeof(record))) {
        DWORD written = 0;
        WriteFile(log, record, static_cast<DWORD>(size), &written, nullptr);
    }
    if (report.step || report.fallbackReason) {
        char requested[MAX_PATH * 4]{};
        char actual[MAX_PATH * 4]{};
        WideCharToMultiByte(CP_UTF8, 0, report.requested, -1, requested, sizeof(requested), nullptr, nullptr);
        WideCharToMultiByte(CP_UTF8, 0, report.actual, -1, actual, sizeof(actual), nullptr, nullptr);
        char error[16] = "n/a";
        if (report.hasError) std::snprintf(error, sizeof(error), "%lu", report.error);
        char detail[sizeof(requested) + sizeof(actual) + 256];
        const int count = std::snprintf(detail, sizeof(detail),
            "first_failure=%s\nresult=%lu\nwin32=%s\nfallback_reason=%lu\n"
            "proxy_handle=%p\nloaded_handle=%p\nrequested=%s\nactual=%s\n",
            report.step ? report.step : "none", report.result, error, report.fallbackReason,
            static_cast<void*>(report.proxy), static_cast<void*>(report.system), requested, actual);
        if (count > 0 && count < static_cast<int>(sizeof(detail))) {
            DWORD written = 0;
            WriteFile(log, detail, static_cast<DWORD>(count), &written, nullptr);
        }
    }
    CloseHandle(log);
}

BOOL CALLBACK Initialize(PINIT_ONCE, PVOID, PVOID*) noexcept {
    InitReport report{};
    if (const HMODULE system = LoadSystemD3D9(report)) {
        dispatch.create9 = Resolve<decltype(dispatch.create9)>(system, "Direct3DCreate9", report);
        dispatch.beginEvent = Resolve<decltype(dispatch.beginEvent)>(system, "D3DPERF_BeginEvent", report);
        dispatch.endEvent = Resolve<decltype(dispatch.endEvent)>(system, "D3DPERF_EndEvent", report);
        dispatch.setOptions = Resolve<decltype(dispatch.setOptions)>(system, "D3DPERF_SetOptions", report);
    }
    hostBuild = VerifyHostBuild();
    WriteDiagnostics(report);
    initialized.store(true, std::memory_order_release);
    return TRUE;
}

const Dispatch& GetDispatch() noexcept {
    if (!initialized.load(std::memory_order_acquire)) {
        const DWORD callerError = GetLastError();
        const BOOL ready = InitOnceExecuteOnce(&initOnce, Initialize, nullptr, nullptr);
        SetLastError(callerError);
        if (!ready) {
            static constexpr Dispatch unavailable{};
            return unavailable;
        }
    }
    return dispatch;
}

} // namespace

extern "C" IDirect3D9* WINAPI ProxyCreate9(UINT sdkVersion) noexcept {
    const auto create = GetDispatch().create9;
    return create ? create(sdkVersion) : nullptr;
}

extern "C" int WINAPI ProxyBeginEvent(D3DCOLOR color, LPCWSTR title) noexcept {
    const auto begin = GetDispatch().beginEvent;
    return begin ? begin(color, title) : -1;
}

extern "C" int WINAPI ProxyEndEvent() noexcept {
    const auto end = GetDispatch().endEvent;
    return end ? end() : -1;
}

extern "C" void WINAPI ProxySetOptions(DWORD options) noexcept {
    if (const auto set = GetDispatch().setOptions) {
        set(options);
    }
}
