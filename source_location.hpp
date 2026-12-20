#pragma once

// SourceLocation replacement for ftl::SourceLocation.
// Замена ftl::SourceLocation на собственный тип.

namespace ftl {

#if defined(__clang__) && defined(__has_builtin)
#  if __has_builtin(__builtin_COLUMN)
#    define FTL_SOURCE_COLUMN __builtin_COLUMN()
#  else
#    define FTL_SOURCE_COLUMN 0u
#  endif
#elif defined(__GNUC__) && defined(__has_builtin)
#  if __has_builtin(__builtin_COLUMN)
#    define FTL_SOURCE_COLUMN __builtin_COLUMN()
#  else
#    define FTL_SOURCE_COLUMN 0u
#  endif
#else
#  define FTL_SOURCE_COLUMN 0u
#endif

class SourceLocation {
public:
    constexpr SourceLocation() noexcept
        : File_(""), Line_(0), Column_(0) {}
    constexpr SourceLocation(const char* file, unsigned int line,
                             unsigned int column) noexcept
        : File_(file), Line_(line), Column_(column) {}

    static constexpr SourceLocation current(
        const char* file = __builtin_FILE(),
        unsigned int line = __builtin_LINE(),
        unsigned int column = FTL_SOURCE_COLUMN) noexcept {
        return SourceLocation(file, line, column);
    }

    constexpr const char* file_name() const noexcept { return File_; }
    constexpr unsigned int line() const noexcept { return Line_; }
    constexpr unsigned int column() const noexcept { return Column_; }

private:
    const char* File_;
    unsigned int Line_;
    unsigned int Column_;
};

} // namespace ftl

#undef FTL_SOURCE_COLUMN
