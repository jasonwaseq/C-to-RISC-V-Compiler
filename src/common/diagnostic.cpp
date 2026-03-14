#include "mycc/common/diagnostic.h"

#include <sstream>
#include <string_view>
#include <utility>
#include <vector>

namespace mycc::diag {

void DiagnosticEngine::reportError(SourceLocation location, std::string message) {
    diagnostics_.push_back(Diagnostic{Level::Error, location, std::move(message)});
}

void DiagnosticEngine::reportWarning(SourceLocation location, std::string message) {
    diagnostics_.push_back(Diagnostic{Level::Warning, location, std::move(message)});
}

bool DiagnosticEngine::hasErrors() const {
    for (const auto& diagnostic : diagnostics_) {
        if (diagnostic.level == Level::Error) {
            return true;
        }
    }
    return false;
}

const std::vector<Diagnostic>& DiagnosticEngine::diagnostics() const {
    return diagnostics_;
}

namespace {

std::vector<std::string_view> splitLines(std::string_view source_text) {
    std::vector<std::string_view> lines;
    std::size_t start = 0;
    while (start <= source_text.size()) {
        const std::size_t newline = source_text.find('\n', start);
        if (newline == std::string_view::npos) {
            lines.push_back(source_text.substr(start));
            break;
        }
        lines.push_back(source_text.substr(start, newline - start));
        start = newline + 1;
    }
    return lines;
}

}  // namespace

std::string DiagnosticEngine::formatAll(const std::string& file_name, std::string_view source_text) const {
    std::ostringstream out;
    const auto source_lines = splitLines(source_text);

    for (const auto& diagnostic : diagnostics_) {
        if (!file_name.empty()) {
            out << file_name << ":";
        }

        out << diagnostic.location.line << ":" << diagnostic.location.column << ": ";
        out << (diagnostic.level == Level::Error ? "error: " : "warning: ");
        out << diagnostic.message << "\n";

        if (!source_lines.empty() && diagnostic.location.line > 0 && diagnostic.location.line <= source_lines.size()) {
            const std::string_view line_text = source_lines[diagnostic.location.line - 1];
            out << "  | " << line_text << "\n";
            const std::size_t caret_column =
                diagnostic.location.column > 0 ? diagnostic.location.column - 1 : 0;
            out << "  | " << std::string(caret_column, ' ') << "^\n";
        }
    }

    return out.str();
}

}  // namespace mycc::diag
