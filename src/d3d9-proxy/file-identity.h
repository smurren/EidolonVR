#pragma once

#include <windows.h>
#include <cstring>

namespace eidolonvr {

struct FileIdentityResult {
    bool equal;
    const char* failedOperation;
    DWORD error;
};

inline bool EqualFileIds(const FILE_ID_INFO& left, const FILE_ID_INFO& right) noexcept {
    return left.VolumeSerialNumber == right.VolumeSerialNumber &&
           std::memcmp(left.FileId.Identifier, right.FileId.Identifier,
                       sizeof(left.FileId.Identifier)) == 0;
}

inline FileIdentityResult CompareFileIdentity(const wchar_t* requested, const wchar_t* actual) noexcept {
    constexpr DWORD sharing = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    const HANDLE first = CreateFileW(requested, FILE_READ_ATTRIBUTES, sharing, nullptr,
                                     OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (first == INVALID_HANDLE_VALUE) return {false, "CreateFileW(requested)", GetLastError()};

    // Keep both files open through comparison so their IDs cannot be recycled between queries.
    FileIdentityResult result{};
    const HANDLE second = CreateFileW(actual, FILE_READ_ATTRIBUTES, sharing, nullptr,
                                      OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (second == INVALID_HANDLE_VALUE) {
        result = {false, "CreateFileW(actual)", GetLastError()};
    } else {
        FILE_ID_INFO expected{}, observed{};
        if (!GetFileInformationByHandleEx(first, FileIdInfo, &expected, sizeof(expected))) {
            result = {false, "FileIdInfo(requested)", GetLastError()};
        } else if (!GetFileInformationByHandleEx(second, FileIdInfo, &observed, sizeof(observed))) {
            result = {false, "FileIdInfo(actual)", GetLastError()};
        } else {
            result.equal = EqualFileIds(expected, observed);
        }
        CloseHandle(second);
    }
    CloseHandle(first);
    return result;
}

} // namespace eidolonvr
