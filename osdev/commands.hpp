#pragma once

#include "../types.hpp"

#ifndef FTL_OSDEV_CMD_HOOK
#define FTL_OSDEV_CMD_HOOK(cmdId, arg0, arg1) ((void)(cmdId), (void)(arg0), (void)(arg1), 0)
#endif

namespace ftl::osdev {

struct cmdResult {
    int32_t code = 0;
    uint64_t value = 0;
};

struct shellCmd {
    const char* name = nullptr;
    int32_t (*handler)(int32_t argc, const char* const* argv) = nullptr;
};

inline cmdResult execCmd(const char* name, int32_t argc = 0, const char* const* argv = nullptr) noexcept {
    (void)argv;
    const int32_t rc = static_cast<int32_t>(
        FTL_OSDEV_CMD_HOOK(0, static_cast<uint64_t>(argc), reinterpret_cast<uint64_t>(name)));
    return cmdResult{rc, 0};
}

inline cmdResult cmdPs() noexcept { return execCmd("ps"); }
inline cmdResult cmdLs(const char* path = "/") noexcept {
    const char* args[1]{path};
    return execCmd("ls", 1, args);
}
inline cmdResult cmdKill(uint32_t pid) noexcept {
    return cmdResult{static_cast<int32_t>(FTL_OSDEV_CMD_HOOK(1, pid, 0)), pid};
}
inline cmdResult cmdUptime() noexcept { return execCmd("uptime"); }

} // namespace ftl::osdev
