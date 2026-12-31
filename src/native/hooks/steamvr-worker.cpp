#include "steamvr-worker.h"
#ifdef EIDOLON_WORLD
#include "../../render/worker.h"
#endif
#include <cstddef>
#include <cstdio>
#include <cwchar>

HmdOrientation steamVrOrientation;

namespace {
HANDLE OpenTrialEvent(const wchar_t* suffix, DWORD access) noexcept {
    wchar_t name[96];
    const auto length = GetEnvironmentVariableW(L"EIDOLONVR_VR_EVENTS", name, _countof(name));
    const auto suffixLength = std::wcslen(suffix);
    if (!length || length + suffixLength >= _countof(name)) return nullptr;
    for (size_t i = 0; i <= suffixLength; ++i) name[length + i] = suffix[i];
    return OpenEventW(access, FALSE, name);
}

std::FILE* OpenLog() noexcept {
    wchar_t path[MAX_PATH];
    const auto length = GetEnvironmentVariableW(L"EIDOLONVR_VR_LOG", path, _countof(path));
    return length && length < _countof(path) ? _wfopen(L"NUL",L"w") : nullptr;
}

void RunTrial(HANDLE stop,HANDLE recenter,FILE* log) noexcept {
    wchar_t path[MAX_PATH]{};
    const auto n=GetEnvironmentVariableW(L"EIDOLONVR_XR_CLIENT",path,_countof(path));
    if (!world::arm || !n || n>=_countof(path) || path[1]!=L':' || path[2]!=L'\\') {
        fprintf(log,"error missing XR launch configuration\n");
        return;
    }
    world::run(path,stop,recenter,log);
}

DWORD WINAPI Worker(void*) noexcept {
    const HANDLE stop = OpenTrialEvent(L"-stop", SYNCHRONIZE);
    const HANDLE recenter = OpenTrialEvent(L"-recenter", SYNCHRONIZE);
    const HANDLE done = OpenTrialEvent(L"-done", EVENT_MODIFY_STATE);
    if (auto* log = OpenLog()) {
        if (stop && recenter && done) RunTrial(stop, recenter, log);
        else std::fputs("error opening headset trial control events\n", log);
        std::fclose(log);
    }
    if (stop) CloseHandle(stop);
    if (recenter) CloseHandle(recenter);
    if (done) {
        SetEvent(done);
        CloseHandle(done);
    }
    return 0;
}
} // namespace

void StartSteamVrWorker() noexcept {
    world::dimensionsReady=CreateEventW(nullptr,TRUE,FALSE,nullptr);
    const HANDLE thread = world::dimensionsReady?CreateThread(nullptr, 0, Worker, nullptr, 0, nullptr):nullptr;
    if (thread) {
        HANDLE events[]={thread,world::dimensionsReady};
        WaitForMultipleObjects(2,events,FALSE,INFINITE);
        CloseHandle(thread);
    }
    if(world::dimensionsReady)CloseHandle(world::dimensionsReady);
    if(!thread) {
        const auto error = GetLastError();
        if (auto* log = OpenLog()) {
            std::fprintf(log, "error creating OpenXR worker win32=%lu\n", error);
            std::fclose(log);
        }
        if (const HANDLE done = OpenTrialEvent(L"-done", EVENT_MODIFY_STATE)) {
            SetEvent(done);
            CloseHandle(done);
        }
    }
}
