#include "kestrel/version.hpp"

#ifndef KESTREL_VERSION
#define KESTREL_VERSION "0.0.0"
#endif

namespace kestrel {

std::string_view version() noexcept {
    return KESTREL_VERSION;
}

}  // namespace kestrel
