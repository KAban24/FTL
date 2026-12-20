#if !defined(_WIN32) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE 1
#endif

#include "os/dynamic_library.hpp"

#include "sys.hpp"
#include "cstr.hpp"

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX 1
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN 1
#endif
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0A00
#endif
#include <windows.h>
#elif !defined(__EMSCRIPTEN__)
#include <dlfcn.h>
#endif

namespace ftl {
namespace os {
namespace {

#if defined(_WIN32)
Error MapWin32LibraryError(unsigned long code) noexcept {
    switch (code) {
        case ERROR_FILE_NOT_FOUND:
        case ERROR_PATH_NOT_FOUND:
        case ERROR_MOD_NOT_FOUND:
            return Error::NotFound;
        case ERROR_ACCESS_DENIED:
            return Error::PermissionDenied;
        case ERROR_NOT_ENOUGH_MEMORY:
        case ERROR_OUTOFMEMORY:
            return Error::OutOfMemory;
        case ERROR_INVALID_PARAMETER:
            return Error::InvalidArgument;
        case ERROR_BAD_EXE_FORMAT:
        default:
            return Error::IoError;
    }
}
#elif !defined(__EMSCRIPTEN__)
Error MapDlErrorText(const char* message) noexcept {
    if (message == nullptr) {
        return Error::IoError;
    }
    if (ftl::cstr::FindStr(message, "No such file or directory") != nullptr ||
        ftl::cstr::FindStr(message, "cannot open shared object file") != nullptr ||
        ftl::cstr::FindStr(message, "image not found") != nullptr ||
        ftl::cstr::FindStr(message, "not found") != nullptr) {
        return Error::NotFound;
    }
    if (ftl::cstr::FindStr(message, "Permission denied") != nullptr ||
        ftl::cstr::FindStr(message, "not permitted") != nullptr ||
        ftl::cstr::FindStr(message, "Operation not permitted") != nullptr) {
        return Error::PermissionDenied;
    }
    if (ftl::cstr::FindStr(message, "Out of memory") != nullptr ||
        ftl::cstr::FindStr(message, "out of memory") != nullptr ||
        ftl::cstr::FindStr(message, "Cannot allocate memory") != nullptr ||
        ftl::cstr::FindStr(message, "cannot allocate memory") != nullptr ||
        ftl::cstr::FindStr(message, "not enough memory") != nullptr) {
        return Error::OutOfMemory;
    }
    if (ftl::cstr::FindStr(message, "invalid mode") != nullptr ||
        ftl::cstr::FindStr(message, "invalid pointer") != nullptr) {
        return Error::InvalidArgument;
    }
    return Error::IoError;
}

Error MapDlSymbolError(const char* message) noexcept {
    if (message != nullptr &&
        (ftl::cstr::FindStr(message, "out of memory") != nullptr ||
         ftl::cstr::FindStr(message, "Out of memory") != nullptr ||
         ftl::cstr::FindStr(message, "Cannot allocate memory") != nullptr)) {
        return Error::OutOfMemory;
    }
    return Error::NotFound;
}
#endif

} // namespace

DynamicLibrary::DynamicLibrary() noexcept
    : nativeHandle_(nullptr), owned_(false), lastError_(Error::None) {}

DynamicLibrary::~DynamicLibrary() noexcept {
    if (nativeHandle_ != nullptr) {
        static_cast<void>(Close());
    }
}

DynamicLibrary::DynamicLibrary(DynamicLibrary&& other) noexcept
    : nativeHandle_(other.nativeHandle_),
      owned_(other.owned_),
      lastError_(other.lastError_.load(ftl::MemoryOrder::Relaxed)) {
    other.nativeHandle_ = nullptr;
    other.owned_ = false;
    other.lastError_.store(Error::None, ftl::MemoryOrder::Relaxed);
}

DynamicLibrary& DynamicLibrary::operator=(DynamicLibrary&& other) noexcept {
    if (this != &other) {
        if (nativeHandle_ != nullptr) {
            static_cast<void>(Close());
        }
        nativeHandle_ = other.nativeHandle_;
        owned_ = other.owned_;
        lastError_.store(other.lastError_.load(ftl::MemoryOrder::Relaxed),
                         ftl::MemoryOrder::Relaxed);
        other.nativeHandle_ = nullptr;
        other.owned_ = false;
        other.lastError_.store(Error::None, ftl::MemoryOrder::Relaxed);
    }
    return *this;
}

Error DynamicLibrary::Open(const char* path) noexcept {
    if (nativeHandle_ != nullptr) {
        static_cast<void>(Close());
    }
    lastError_.store(Error::None, ftl::MemoryOrder::Relaxed);
    if (path != nullptr && path[0] == '\0') {
        return Record(Error::InvalidArgument);
    }

#if defined(_WIN32)
    if (path == nullptr) {
        HMODULE module = GetModuleHandleW(nullptr);
        if (module == nullptr) {
            return Record(MapWin32LibraryError(GetLastError()));
        }
        nativeHandle_ = static_cast<void*>(module);
        owned_ = false;
        lastError_.store(Error::None, ftl::MemoryOrder::Relaxed);
        return Error::None;
    }

    const int length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS,
                                           path, -1, nullptr, 0);
    if (length <= 0) {
        return Record(Error::InvalidArgument);
    }
    constexpr int kStackChars = 512;
    wchar_t stackBuffer[kStackChars];
    wchar_t* widePath = stackBuffer;
    bool heapAllocated = false;
    if (length > kStackChars) {
        widePath = static_cast<wchar_t*>(
            HeapAlloc(GetProcessHeap(), 0,
                      static_cast<SIZE_T>(length) * sizeof(wchar_t)));
        if (widePath == nullptr) {
            return Record(Error::OutOfMemory);
        }
        heapAllocated = true;
    }
    if (MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1,
                            widePath, length) == 0) {
        const DWORD code = GetLastError();
        if (heapAllocated) {
            static_cast<void>(HeapFree(GetProcessHeap(), 0, widePath));
        }
        return Record(MapWin32LibraryError(code));
    }
    HMODULE module = LoadLibraryW(widePath);
    const DWORD code = module == nullptr ? GetLastError() : ERROR_SUCCESS;
    if (heapAllocated) {
        static_cast<void>(HeapFree(GetProcessHeap(), 0, widePath));
    }
    if (module == nullptr) {
        return Record(MapWin32LibraryError(code));
    }
    nativeHandle_ = static_cast<void*>(module);
    owned_ = true;
    lastError_.store(Error::None, ftl::MemoryOrder::Relaxed);
    return Error::None;
#elif defined(__EMSCRIPTEN__)
    static_cast<void>(path);
    return Record(Error::NotSupported);
#else
    dlerror();
    void* handle = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    if (handle == nullptr) {
        const char* message = dlerror();
        return Record(MapDlErrorText(message));
    }
    nativeHandle_ = handle;
    owned_ = true;
    lastError_.store(Error::None, ftl::MemoryOrder::Relaxed);
    return Error::None;
#endif
}

Result<DynamicLibrary> DynamicLibrary::Load(const char* path) noexcept {
    DynamicLibrary library;
    const Error error = library.Open(path);
    return Result<DynamicLibrary>(static_cast<DynamicLibrary&&>(library),
                                  error);
}

Error DynamicLibrary::Close() noexcept {
    if (nativeHandle_ == nullptr) {
        lastError_.store(Error::None, ftl::MemoryOrder::Relaxed);
        return Error::None;
    }
    Error result = Error::None;
#if defined(_WIN32)
    if (owned_) {
        if (FreeLibrary(static_cast<HMODULE>(nativeHandle_)) == 0) {
            result = MapWin32LibraryError(GetLastError());
        }
    }
#elif defined(__EMSCRIPTEN__)
    result = Error::NotSupported;
#else
    if (owned_) {
        dlerror();
        if (dlclose(nativeHandle_) != 0) {
            const char* message = dlerror();
            result = message != nullptr ? MapDlErrorText(message)
                                        : Error::IoError;
        }
    }
#endif
    nativeHandle_ = nullptr;
    owned_ = false;
    lastError_.store(result, ftl::MemoryOrder::Relaxed);
    return result;
}

Error DynamicLibrary::FindSymbolRaw(const char* name,
                                    void** outAddress) const noexcept {
    if (nativeHandle_ == nullptr) {
        return Record(Error::Closed);
    }
    if (name == nullptr || name[0] == '\0' || outAddress == nullptr) {
        return Record(Error::InvalidArgument);
    }
    *outAddress = nullptr;

#if defined(_WIN32)
    FARPROC procedure =
        GetProcAddress(static_cast<HMODULE>(nativeHandle_), name);
    if (procedure == nullptr) {
        const DWORD code = GetLastError();
        if (code == ERROR_PROC_NOT_FOUND || code == ERROR_MOD_NOT_FOUND) {
            return Record(Error::NotFound);
        }
        return Record(MapWin32LibraryError(code));
    }
    void* address = nullptr;
    constexpr Size kCopySize =
        sizeof(address) < sizeof(procedure) ? sizeof(address)
                                            : sizeof(procedure);
    ftl::mem::Copy(&address, &procedure, kCopySize);
    *outAddress = address;
    lastError_.store(Error::None, ftl::MemoryOrder::Relaxed);
    return Error::None;
#elif defined(__EMSCRIPTEN__)
    return Record(Error::NotSupported);
#else
    dlerror();
    void* symbol = dlsym(nativeHandle_, name);
    const char* message = dlerror();
    if (message != nullptr) {
        return Record(MapDlSymbolError(message));
    }
    if (symbol == nullptr) {
        return Record(Error::NotFound);
    }
    *outAddress = symbol;
    lastError_.store(Error::None, ftl::MemoryOrder::Relaxed);
    return Error::None;
#endif
}

} // namespace os
} // namespace ftl
