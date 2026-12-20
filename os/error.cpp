#include "error.hpp"

namespace ftl {
namespace os {

const char* ErrorName(Error error) noexcept {
    switch (error) {
        case Error::None: return "None";
        case Error::InvalidArgument: return "InvalidArgument";
        case Error::PermissionDenied: return "PermissionDenied";
        case Error::NotFound: return "NotFound";
        case Error::AlreadyExists: return "AlreadyExists";
        case Error::OutOfMemory: return "OutOfMemory";
        case Error::NotSupported: return "NotSupported";
        case Error::Busy: return "Busy";
        case Error::Interrupted: return "Interrupted";
        case Error::WouldBlock: return "WouldBlock";
        case Error::BrokenPipe: return "BrokenPipe";
        case Error::TimedOut: return "TimedOut";
        case Error::IoError: return "IoError";
        case Error::Overflow: return "Overflow";
        case Error::Closed: return "Closed";
        case Error::Unknown: return "Unknown";
    }
    return "Unknown";
}

} // namespace os
} // namespace ftl
