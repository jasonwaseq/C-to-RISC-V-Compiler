#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace mycc::diag {

struct SourceLocation {
    std::size_t line = 1;
    std::size_t column = 1;
    std::size_t offset = 0;
};

enum class Level {
    Error,
    Warning
};

struct Diagnostic {
    Level level = Level::Error;
    SourceLocation location{};
    std::string message;
};

class DiagnosticEngine {
public:
    void reportError(SourceLocation location, std::string message);
    void reportWarning(SourceLocation location, std::string message);

    [[nodiscard]] bool hasErrors() const;
    [[nodiscard]] const std::vector<Diagnostic>& diagnostics() const;
    [[nodiscard]] std::string formatAll(const std::string& file_name = "",
                                        std::string_view source_text = "") const;

private:
    std::vector<Diagnostic> diagnostics_;
};

}  // namespace mycc::diag
