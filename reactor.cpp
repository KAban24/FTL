// Reactor translation unit: anchor and native backend name.
// Единица трансляции реактора: якорь и имя нативного бэкенда.

#include "reactor.hpp"

namespace ftl::sf::net {

const char* NativeReactorBackendName() noexcept {
    return NativeReactor::BackendName();
}

} // namespace ftl::sf::net
