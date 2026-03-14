#include <cstdlib>
#include <iostream>
#include <string>
#include <vector>

#include "mycc/common/diagnostic.h"
#include "mycc/lexer/lexer.h"
#include "mycc/lexer/token.h"

namespace {

using mycc::lexer::TokenKind;

struct TestResult {
    int passed = 0;
    int failed = 0;
};

void expect(bool condition, const std::string& message, TestResult& result) {
    if (condition) {
        ++result.passed;
    } else {
        ++result.failed;
        std::cerr << "FAIL: " << message << "\n";
    }
}

std::vector<mycc::lexer::Token> lex(const std::string& source, mycc::diag::DiagnosticEngine& diagnostics) {
    mycc::lexer::Lexer lexer(source, diagnostics);
    return lexer.tokenize();
}

void testKeywordsAndIdentifiers(TestResult& result) {
    mycc::diag::DiagnosticEngine diagnostics;
    const auto tokens = lex("int main(){return foo1;}", diagnostics);

    expect(!diagnostics.hasErrors(), "keywords/identifiers should lex without errors", result);
    expect(tokens.size() == 10, "token count should include EOF", result);
    expect(tokens[0].kind == TokenKind::KwInt, "first token should be KwInt", result);
    expect(tokens[1].kind == TokenKind::Identifier && tokens[1].lexeme == "main",
           "main should be identifier", result);
    expect(tokens[4].kind == TokenKind::LBrace, "expected LBrace", result);
    expect(tokens[5].kind == TokenKind::KwReturn, "expected return keyword", result);
    expect(tokens[6].kind == TokenKind::Identifier && tokens[6].lexeme == "foo1",
           "foo1 should be identifier", result);
}

void testOperatorsAndPunctuation(TestResult& result) {
    mycc::diag::DiagnosticEngine diagnostics;
    const auto tokens = lex("a<=b && c!=d || e==f; a=b+3*(4-2)/5%2;", diagnostics);

    expect(!diagnostics.hasErrors(), "operator-heavy input should lex without errors", result);
    expect(tokens[1].kind == TokenKind::LessEqual, "<= token missing", result);
    expect(tokens[3].kind == TokenKind::AndAnd, "&& token missing", result);
    expect(tokens[5].kind == TokenKind::BangEqual, "!= token missing", result);
    expect(tokens[7].kind == TokenKind::OrOr, "|| token missing", result);
    expect(tokens[9].kind == TokenKind::EqualEqual, "== token missing", result);
    expect(tokens[11].kind == TokenKind::Semicolon, "semicolon token missing", result);
}

void testLineAndColumnTracking(TestResult& result) {
    mycc::diag::DiagnosticEngine diagnostics;
    const auto tokens = lex("int x;\nreturn x;\n", diagnostics);

    expect(!diagnostics.hasErrors(), "line/column test should lex without errors", result);
    expect(tokens[0].location.line == 1 && tokens[0].location.column == 1,
           "int should start at 1:1", result);
    expect(tokens[1].location.line == 1 && tokens[1].location.column == 5,
           "x should be at 1:5", result);
    expect(tokens[3].location.line == 2 && tokens[3].location.column == 1,
           "return should start at 2:1", result);
}

void testCommentsAreSkipped(TestResult& result) {
    mycc::diag::DiagnosticEngine diagnostics;
    const auto tokens = lex(
        "int x; // comment\n"
        "/* block */ return x;",
        diagnostics);

    expect(!diagnostics.hasErrors(), "comments should be skipped without errors", result);
    expect(tokens[0].kind == TokenKind::KwInt, "expected int token", result);
    expect(tokens[3].kind == TokenKind::KwReturn, "expected return after comments", result);
}

void testInvalidCharacterReportsError(TestResult& result) {
    mycc::diag::DiagnosticEngine diagnostics;
    const auto tokens = lex("int x = @;", diagnostics);

    (void)tokens;
    expect(diagnostics.hasErrors(), "invalid character should produce an error", result);
    expect(!diagnostics.diagnostics().empty(), "error list should be populated", result);
}

void testBreakContinueAndBracketTokens(TestResult& result) {
    mycc::diag::DiagnosticEngine diagnostics;
    const auto tokens = lex("while(x){ if(x){continue;} break; arr[3]; }", diagnostics);

    expect(!diagnostics.hasErrors(), "break/continue/brackets should lex without errors", result);
    bool saw_break = false;
    bool saw_continue = false;
    bool saw_lbracket = false;
    bool saw_rbracket = false;
    for (const auto& token : tokens) {
        saw_break = saw_break || token.kind == TokenKind::KwBreak;
        saw_continue = saw_continue || token.kind == TokenKind::KwContinue;
        saw_lbracket = saw_lbracket || token.kind == TokenKind::LBracket;
        saw_rbracket = saw_rbracket || token.kind == TokenKind::RBracket;
    }
    expect(saw_break, "should lex break keyword", result);
    expect(saw_continue, "should lex continue keyword", result);
    expect(saw_lbracket, "should lex '[' token", result);
    expect(saw_rbracket, "should lex ']' token", result);
}

}  // namespace

int main() {
    TestResult result;

    testKeywordsAndIdentifiers(result);
    testOperatorsAndPunctuation(result);
    testLineAndColumnTracking(result);
    testCommentsAreSkipped(result);
    testInvalidCharacterReportsError(result);
    testBreakContinueAndBracketTokens(result);

    std::cout << "Passed: " << result.passed << ", Failed: " << result.failed << "\n";
    return result.failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
