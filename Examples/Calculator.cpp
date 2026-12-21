// FTL core calculator example: expression parser, evaluator and REPL.
// Пример ядра FTL: консольный калькулятор выражений и REPL.

#include "ftl.hpp"

namespace calc {


inline constexpr size_t kMaxDepth = 128;
inline constexpr size_t kMaxArgs = 8;
inline constexpr size_t kMaxHistory = 200;
inline constexpr size_t kHistoryView = 8;
inline constexpr size_t kLineCapacity = 1024;
inline constexpr double kPi = 3.14159265358979323846;
inline constexpr double kE = 2.71828182845904523536;

// ---------------------------------------------------------------------------
// Diagnostics and session state
// ---------------------------------------------------------------------------

struct Diagnostic {
    bool Failed = false;
    size_t Column = 0;
    ftl::string Message;

    void Clear() {
        Failed = false;
        Column = 0;
        Message.clear();
    }

    void Fail(size_t column, const char* message) {
        if (Failed) {
            return;
        }
        Failed = true;
        Column = column;
        Message = message;
    }

    void Fail(size_t column, const ftl::string& message) {
        if (Failed) {
            return;
        }
        Failed = true;
        Column = column;
        Message = message;
    }
};

struct HistoryItem {
    ftl::string Expression;
    ftl::string Outcome;
    bool Ok = false;
};

struct Session {
    ftl::hashMap<ftl::string, double> Variables;
    ftl::vector<HistoryItem> History;
    bool RecordHistory = true;

    Session() { ResetVariables(); }

    void ResetVariables() {
        Variables.clear();
        (void)Variables.insert(ftl::string("pi"), kPi);
        (void)Variables.insert(ftl::string("e"), kE);
    }

    void AddHistory(const ftl::string& expression, const ftl::string& outcome,
                    bool ok) {
        if (!RecordHistory) {
            return;
        }
        if (History.size() >= kMaxHistory) {
            (void)History.erase(0u);
        }
        HistoryItem item;
        item.Expression = expression;
        item.Outcome = outcome;
        item.Ok = ok;
        (void)History.push_back(item);
    }
};

// ---------------------------------------------------------------------------
// Numeric helpers (no CRT)
// ---------------------------------------------------------------------------

inline bool IsFiniteDouble(double value) noexcept {
    return value == value &&
           value <= ftl::NumericLimits<double>::Max() &&
           value >= ftl::NumericLimits<double>::Lowest();
}

inline double AbsDouble(double value) noexcept {
    return value < 0.0 ? -value : value;
}

// Truncates toward zero without invoking UB for out-of-range values.
inline double TruncateDouble(double value) noexcept {
    constexpr double kSafeLimit = 9.0e18;
    if (value >= kSafeLimit || value <= -kSafeLimit || !IsFiniteDouble(value)) {
        return value;
    }
    return static_cast<double>(static_cast<int64_t>(value));
}

inline double ModuloDouble(double lhs, double rhs) noexcept {
    const double quotient = TruncateDouble(lhs / rhs);
    return lhs - quotient * rhs;
}

inline double ReduceAngle(double x) noexcept {
    const double twoPi = 2.0 * kPi;
    const double turns = TruncateDouble(x / twoPi);
    double reduced = x - turns * twoPi;
    if (reduced > kPi) {
        reduced -= twoPi;
    } else if (reduced < -kPi) {
        reduced += twoPi;
    }
    return reduced;
}

inline double SinDouble(double x) noexcept {
    const double r = ReduceAngle(x);
    const double square = r * r;
    double term = r;
    double sum = r;
    for (int k = 1; k <= 24; ++k) {
        const double denom = static_cast<double>((2 * k) * (2 * k + 1));
        term = -term * square / denom;
        sum += term;
    }
    return sum;
}

inline double CosDouble(double x) noexcept {
    const double r = ReduceAngle(x);
    const double square = r * r;
    double term = 1.0;
    double sum = 1.0;
    for (int k = 1; k <= 24; ++k) {
        const double denom = static_cast<double>((2 * k - 1) * (2 * k));
        term = -term * square / denom;
        sum += term;
    }
    return sum;
}

// ---------------------------------------------------------------------------
// Lexer
// ---------------------------------------------------------------------------

enum class TokenKind : uint8_t {
    Number,
    Identifier,
    Plus,
    Minus,
    Star,
    Slash,
    Percent,
    LParen,
    RParen,
    Comma,
    Assign,
    End,
};

struct Token {
    TokenKind Kind = TokenKind::End;
    size_t Column = 1;
    size_t Start = 0;
    size_t Length = 0;
    double Value = 0.0;
};

inline bool IsDigit(char c) noexcept { return c >= '0' && c <= '9'; }

inline bool IsIdentStart(char c) noexcept {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

inline bool IsIdentPart(char c) noexcept {
    return IsIdentStart(c) || IsDigit(c);
}

inline bool IsWhitespace(char c) noexcept {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

void DescribeToken(const ftl::string& source, const Token& token,
                   ftl::string& out) {
    switch (token.Kind) {
    case TokenKind::Number:
        out += "number";
        break;
    case TokenKind::Identifier:
        out += "identifier '";
        out.append(source.data() + token.Start, token.Length);
        out += "'";
        break;
    case TokenKind::Plus:
        out += "'+'";
        break;
    case TokenKind::Minus:
        out += "'-'";
        break;
    case TokenKind::Star:
        out += "'*'";
        break;
    case TokenKind::Slash:
        out += "'/'";
        break;
    case TokenKind::Percent:
        out += "'%'";
        break;
    case TokenKind::LParen:
        out += "'('";
        break;
    case TokenKind::RParen:
        out += "')'";
        break;
    case TokenKind::Comma:
        out += "','";
        break;
    case TokenKind::Assign:
        out += "'='";
        break;
    case TokenKind::End:
        out += "end of expression";
        break;
    }
}

bool Tokenize(const ftl::string& source, ftl::vector<Token>& tokens,
              Diagnostic& diag) {
    tokens.clear();
    const char* text = source.c_str();
    const size_t length = source.size();
    if (!tokens.reserve(length / 2u + 4u)) {
        diag.Fail(1u, "out of memory");
        return false;
    }
    size_t index = 0;
    while (index < length) {
        const char c = text[index];
        if (IsWhitespace(c)) {
            ++index;
            continue;
        }
        const size_t column = index + 1u;
        Token token;
        token.Column = column;
        token.Start = index;
        if (IsDigit(c) ||
            (c == '.' && index + 1u < length && IsDigit(text[index + 1u]))) {
            double value = 0.0;
            while (index < length && IsDigit(text[index])) {
                value = value * 10.0 + static_cast<double>(text[index] - '0');
                ++index;
            }
            if (index < length && text[index] == '.') {
                ++index;
                double place = 0.1;
                while (index < length && IsDigit(text[index])) {
                    value += static_cast<double>(text[index] - '0') * place;
                    place *= 0.1;
                    ++index;
                }
            }
            if (index < length &&
                (IsIdentStart(text[index]) || text[index] == '.')) {
                diag.Fail(index + 1u, "invalid character in number literal");
                return false;
            }
            if (!IsFiniteDouble(value)) {
                diag.Fail(column, "number literal is out of range");
                return false;
            }
            token.Kind = TokenKind::Number;
            token.Value = value;
            token.Length = index - token.Start;
        } else if (IsIdentStart(c)) {
            while (index < length && IsIdentPart(text[index])) {
                ++index;
            }
            token.Kind = TokenKind::Identifier;
            token.Length = index - token.Start;
        } else {
            TokenKind kind = TokenKind::End;
            switch (c) {
            case '+':
                kind = TokenKind::Plus;
                break;
            case '-':
                kind = TokenKind::Minus;
                break;
            case '*':
                kind = TokenKind::Star;
                break;
            case '/':
                kind = TokenKind::Slash;
                break;
            case '%':
                kind = TokenKind::Percent;
                break;
            case '(':
                kind = TokenKind::LParen;
                break;
            case ')':
                kind = TokenKind::RParen;
                break;
            case ',':
                kind = TokenKind::Comma;
                break;
            case '=':
                kind = TokenKind::Assign;
                break;
            default: {
                ftl::string message("unexpected character '");
                message += c;
                message += "'";
                diag.Fail(column, message);
                return false;
            }
            }
            token.Kind = kind;
            token.Length = 1u;
            ++index;
        }
        if (!tokens.push_back(token)) {
            diag.Fail(column, "out of memory");
            return false;
        }
    }
    Token endToken;
    endToken.Kind = TokenKind::End;
    endToken.Column = length + 1u;
    endToken.Start = length;
    if (!tokens.push_back(endToken)) {
        diag.Fail(1u, "out of memory");
        return false;
    }
    return true;
}

// ---------------------------------------------------------------------------
// Recursive-descent parser and evaluator
// ---------------------------------------------------------------------------

struct Parser {
    const ftl::string& Source;
    const ftl::vector<Token>& Tokens;
    Session& Context;
    Diagnostic& Diag;
    size_t Index = 0;
    size_t Depth = 0;

    Parser(const ftl::string& source, const ftl::vector<Token>& tokens,
           Session& context, Diagnostic& diag)
        : Source(source), Tokens(tokens), Context(context), Diag(diag) {}

    const Token& Current() const noexcept { return Tokens[Index]; }

    bool At(TokenKind kind) const noexcept { return Current().Kind == kind; }

    ftl::string NameOf(const Token& token) const {
        return ftl::string(Source.data() + token.Start, token.Length);
    }

    void FailExpected(const char* what) {
        ftl::string message("expected ");
        message += what;
        message += ", found ";
        DescribeToken(Source, Current(), message);
        Diag.Fail(Current().Column, message);
    }

    double ParseExpression() {
        if (Depth >= kMaxDepth) {
            Diag.Fail(Current().Column, "expression is nested too deeply");
            return 0.0;
        }
        ++Depth;
        double value = ParseTerm();
        while (!Diag.Failed && (At(TokenKind::Plus) || At(TokenKind::Minus))) {
            const bool add = At(TokenKind::Plus);
            const size_t column = Current().Column;
            ++Index;
            const double rhs = ParseTerm();
            if (Diag.Failed) {
                break;
            }
            value = add ? value + rhs : value - rhs;
            if (!IsFiniteDouble(value)) {
                Diag.Fail(column, "result is not finite");
            }
        }
        --Depth;
        return value;
    }

    double ParseTerm() {
        double value = ParseUnary();
        while (!Diag.Failed &&
               (At(TokenKind::Star) || At(TokenKind::Slash) ||
                At(TokenKind::Percent))) {
            const TokenKind op = Current().Kind;
            const size_t column = Current().Column;
            ++Index;
            const double rhs = ParseUnary();
            if (Diag.Failed) {
                break;
            }
            if (op == TokenKind::Star) {
                value = value * rhs;
            } else if (op == TokenKind::Slash) {
                if (rhs == 0.0) {
                    Diag.Fail(column, "division by zero");
                    break;
                }
                value = value / rhs;
            } else {
                if (rhs == 0.0) {
                    Diag.Fail(column, "modulo by zero");
                    break;
                }
                value = ModuloDouble(value, rhs);
            }
            if (!IsFiniteDouble(value)) {
                Diag.Fail(column, "result is not finite");
            }
        }
        return value;
    }

    double ParseUnary() {
        if (At(TokenKind::Plus) || At(TokenKind::Minus)) {
            if (Depth >= kMaxDepth) {
                Diag.Fail(Current().Column, "expression is nested too deeply");
                return 0.0;
            }
            const bool negate = At(TokenKind::Minus);
            ++Index;
            ++Depth;
            const double value = ParseUnary();
            --Depth;
            return negate ? -value : value;
        }
        return ParsePrimary();
    }

    double ParsePrimary() {
        const Token token = Current();
        if (token.Kind == TokenKind::Number) {
            ++Index;
            return token.Value;
        }
        if (token.Kind == TokenKind::Identifier) {
            ++Index;
            if (At(TokenKind::LParen)) {
                return ParseCall(token);
            }
            const ftl::string name = NameOf(token);
            const double* found = Context.Variables.find(name);
            if (found == nullptr) {
                ftl::string message("unknown variable '");
                message += name;
                message += "'";
                Diag.Fail(token.Column, message);
                return 0.0;
            }
            return *found;
        }
        if (token.Kind == TokenKind::LParen) {
            const size_t openColumn = token.Column;
            ++Index;
            const double value = ParseExpression();
            if (Diag.Failed) {
                return 0.0;
            }
            if (!At(TokenKind::RParen)) {
                ftl::string message("expected ')' to match '(' at column ");
                (void)ftl::conv::Append(message, openColumn);
                Diag.Fail(Current().Column, message);
                return 0.0;
            }
            ++Index;
            return value;
        }
        ftl::string message("expected expression, found ");
        DescribeToken(Source, token, message);
        Diag.Fail(token.Column, message);
        return 0.0;
    }

    double ParseCall(const Token& functionToken) {
        ++Index; // consume '('
        double args[kMaxArgs] = {};
        size_t argCount = 0;
        if (!At(TokenKind::RParen)) {
            for (;;) {
                const double value = ParseExpression();
                if (Diag.Failed) {
                    return 0.0;
                }
                if (argCount < kMaxArgs) {
                    args[argCount] = value;
                }
                ++argCount;
                if (At(TokenKind::Comma)) {
                    ++Index;
                    continue;
                }
                break;
            }
        }
        if (!At(TokenKind::RParen)) {
            ftl::string message("expected ')' to close function call, found ");
            DescribeToken(Source, Current(), message);
            Diag.Fail(Current().Column, message);
            return 0.0;
        }
        ++Index;
        return ApplyFunction(functionToken, args, argCount);
    }

    double FailArity(const ftl::string& name, const Token& functionToken,
                     size_t expected, size_t actual) {
        ftl::string message("function '");
        message += name;
        message += "' expects ";
        (void)ftl::conv::Append(message, expected);
        message += expected == 1u ? " argument, got " : " arguments, got ";
        (void)ftl::conv::Append(message, actual);
        Diag.Fail(functionToken.Column, message);
        return 0.0;
    }

    double ApplyFunction(const Token& functionToken, const double* args,
                         size_t argCount) {
        const ftl::string name = NameOf(functionToken);
        if (name == "sqrt") {
            if (argCount != 1u) {
                return FailArity(name, functionToken, 1u, argCount);
            }
            if (args[0] < 0.0) {
                Diag.Fail(functionToken.Column,
                          "sqrt domain error: argument must be non-negative");
                return 0.0;
            }
            return ftl::ma::core::SqrtDouble(args[0]);
        }
        if (name == "abs") {
            if (argCount != 1u) {
                return FailArity(name, functionToken, 1u, argCount);
            }
            return AbsDouble(args[0]);
        }
        if (name == "sin" || name == "cos") {
            if (argCount != 1u) {
                return FailArity(name, functionToken, 1u, argCount);
            }
            if (AbsDouble(args[0]) > 1.0e9) {
                ftl::string message(name);
                message += " domain error: argument magnitude exceeds 1e9";
                Diag.Fail(functionToken.Column, message);
                return 0.0;
            }
            return name == "sin" ? SinDouble(args[0]) : CosDouble(args[0]);
        }
        if (name == "min" || name == "max") {
            if (argCount != 2u) {
                return FailArity(name, functionToken, 2u, argCount);
            }
            if (name == "min") {
                return args[0] < args[1] ? args[0] : args[1];
            }
            return args[0] > args[1] ? args[0] : args[1];
        }
        ftl::string message("unknown function '");
        message += name;
        message += "'";
        Diag.Fail(functionToken.Column, message);
        return 0.0;
    }
};

bool Evaluate(Session& session, const ftl::string& expression, double& result,
              Diagnostic& diag) {
    diag.Clear();
    ftl::vector<Token> tokens;
    if (!Tokenize(expression, tokens, diag)) {
        return false;
    }
    Parser parser(expression, tokens, session, diag);
    if (tokens.size() >= 2u && tokens[0].Kind == TokenKind::Identifier &&
        tokens[1].Kind == TokenKind::Assign) {
        const ftl::string name(expression.data() + tokens[0].Start,
                               tokens[0].Length);
        if (name == "pi" || name == "e") {
            ftl::string message("cannot assign to constant '");
            message += name;
            message += "'";
            diag.Fail(tokens[0].Column, message);
            return false;
        }
        parser.Index = 2u;
        const double value = parser.ParseExpression();
        if (!diag.Failed && !parser.At(TokenKind::End)) {
            ftl::string message("unexpected token ");
            DescribeToken(expression, parser.Current(), message);
            message += " after expression";
            diag.Fail(parser.Current().Column, message);
        }
        if (diag.Failed) {
            return false;
        }
        if (!IsFiniteDouble(value)) {
            diag.Fail(tokens[0].Column, "result is not finite");
            return false;
        }
        if (!session.Variables.insert(name, value)) {
            diag.Fail(tokens[0].Column, "out of memory while storing variable");
            return false;
        }
        result = value;
        return true;
    }
    const double value = parser.ParseExpression();
    if (!diag.Failed && !parser.At(TokenKind::End)) {
        ftl::string message("unexpected token ");
        DescribeToken(expression, parser.Current(), message);
        message += " after expression";
        diag.Fail(parser.Current().Column, message);
    }
    if (diag.Failed) {
        return false;
    }
    if (!IsFiniteDouble(value)) {
        diag.Fail(1u, "result is not finite");
        return false;
    }
    result = value;
    return true;
}

// ---------------------------------------------------------------------------
// Formatting and output helpers
// ---------------------------------------------------------------------------

ftl::string FormatNumber(double value) {
    if (value == 0.0) {
        value = 0.0; // normalize -0
    }
    return ftl::conv::ToString(value, ftl::conv::FloatFormat{12, false});
}

ftl::string FormatDiagnostic(const Diagnostic& diag) {
    ftl::string text("error at column ");
    (void)ftl::conv::Append(text, diag.Column);
    text += ": ";
    text += diag.Message;
    return text;
}

ftl::string TrimLine(const char* text, size_t length) {
    size_t begin = 0;
    size_t end = length;
    while (begin < end && IsWhitespace(text[begin])) {
        ++begin;
    }
    while (end > begin && IsWhitespace(text[end - 1u])) {
        --end;
    }
    return ftl::string(text + begin, end - begin);
}

bool RunExpression(Session& session, const ftl::string& expression,
                   ftl::string& output, bool& ok) {
    Diagnostic diag;
    double value = 0.0;
    if (!Evaluate(session, expression, value, diag)) {
        ok = false;
        output = FormatDiagnostic(diag);
        session.AddHistory(expression, output, false);
        return false;
    }
    ok = true;
    output = FormatNumber(value);
    session.AddHistory(expression, output, true);
    return true;
}

void PrintHelp() {
    ftl::print("FTL Calculator");
    ftl::print("  operators : + - * / %  ( )  unary +/-");
    ftl::print("  variables : name = expression   e.g. x = 2*(3+4)");
    ftl::print("  functions : sqrt(x) abs(x) min(a,b) max(a,b) sin(x) cos(x)");
    ftl::print("  constants : pi e");
    ftl::print("  commands  : :help  :history  :vars  :clear  :quit");
}

void PrintUsage() {
    ftl::print("Usage: calculator [options]");
    ftl::print("  --eval EXPR   evaluate an expression and print the result (repeatable)");
    ftl::print("  --smoke       run deterministic self-tests");
    ftl::print("  --bench N     benchmark parse+evaluate for N iterations");
    ftl::print("  --help        show this help");
}

void PrintHistory(const Session& session, size_t maxItems) {
    const size_t total = session.History.size();
    if (total == 0u) {
        ftl::print("history is empty");
        return;
    }
    const size_t start = total > maxItems ? total - maxItems : 0u;
    for (size_t i = start; i < total; ++i) {
        const HistoryItem& item = session.History[i];
        ftl::string line("[");
        (void)ftl::conv::Append(line, i + 1u);
        line += "] ";
        line += item.Expression;
        line += item.Ok ? " = " : " ! ";
        line += item.Outcome;
        ftl::print(line.c_str());
    }
}

void PrintVariables(const Session& session) {
    if (session.Variables.size() == 0u) {
        ftl::print("no variables");
        return;
    }
    for (const auto& entry : session.Variables) {
        ftl::string line(entry.key);
        line += " = ";
        line += FormatNumber(entry.value);
        ftl::print(line.c_str());
    }
}

void RenderPanel(const Session& session) {
    ftl::print("=== FTL Calculator ===");
    if (session.History.empty()) {
        ftl::print("no expressions yet; type :help for commands");
        return;
    }
    const size_t total = session.History.size();
    const size_t start = total > kHistoryView ? total - kHistoryView : 0u;
    for (size_t i = start; i < total; ++i) {
        const HistoryItem& item = session.History[i];
        ftl::string line(i + 1u == total ? "> " : "  ");
        line += item.Expression;
        line += item.Ok ? " = " : " ! ";
        line += item.Outcome;
        if (line.size() > 78u) {
            line = ftl::string(line.data(), 75u);
            line += "...";
        }
        ftl::print(line.c_str());
    }
    ftl::print("help: :help  :history  :vars  :clear  :quit");
}

// ---------------------------------------------------------------------------
// Modes
// ---------------------------------------------------------------------------

struct SmokeState {
    size_t Passed = 0;
    size_t Failed = 0;

    void Check(bool condition, const char* label, const char* detail) {
        if (condition) {
            ++Passed;
            return;
        }
        ++Failed;
        ftl::print("FAIL:", label, "-", detail);
    }
};

void SmokeValue(SmokeState& state, Session& session, const char* expression,
                double expected) {
    Diagnostic diag;
    double value = 0.0;
    const bool ok = Evaluate(session, ftl::string(expression), value, diag);
    const double diff = AbsDouble(value - expected);
    const double scale = AbsDouble(expected);
    const bool pass = ok && diff <= 1.0e-9 * (1.0 + scale);
    if (pass) {
        ++state.Passed;
        return;
    }
    ++state.Failed;
    ftl::string detail("expected ");
    detail += FormatNumber(expected);
    if (ok) {
        detail += ", got ";
        detail += FormatNumber(value);
    } else {
        detail += ", got error: ";
        detail += FormatDiagnostic(diag);
    }
    ftl::print("FAIL:", expression, "-", detail.c_str());
}

void SmokeError(SmokeState& state, Session& session, const char* expression,
                const char* expectedMessage, size_t expectedColumn,
                bool exactMessage) {
    Diagnostic diag;
    double value = 0.0;
    const bool ok = Evaluate(session, ftl::string(expression), value, diag);
    bool messageOk = false;
    if (exactMessage) {
        messageOk = diag.Message == expectedMessage;
    } else {
        messageOk = diag.Message.find(expectedMessage) != ftl::kInvalidIndex;
    }
    const bool columnOk =
        expectedColumn == 0u || diag.Column == expectedColumn;
    if (!ok && diag.Failed && messageOk && columnOk) {
        ++state.Passed;
        return;
    }
    ++state.Failed;
    ftl::string detail("expected error '");
    detail += expectedMessage;
    detail += "'";
    if (expectedColumn != 0u) {
        detail += " at column ";
        (void)ftl::conv::Append(detail, expectedColumn);
    }
    if (ok) {
        detail += ", got value ";
        detail += FormatNumber(value);
    } else {
        detail += ", got ";
        detail += FormatDiagnostic(diag);
    }
    ftl::print("FAIL:", expression, "-", detail.c_str());
}

int RunSmoke() {
    Session session;
    SmokeState state;
    SmokeValue(state, session, "2 + 3 * 4", 14.0);
    SmokeValue(state, session, "(2 + 3) * 4", 20.0);
    SmokeValue(state, session, "-3 + +5", 2.0);
    SmokeValue(state, session, "--4", 4.0);
    SmokeValue(state, session, "2 * -3", -6.0);
    SmokeValue(state, session, "0.5 * 4.25", 2.125);
    SmokeValue(state, session, ".5 + 5.", 5.5);
    SmokeValue(state, session, "10 - 2 - 3", 5.0);
    SmokeValue(state, session, "100 / 5 / 2", 10.0);
    SmokeValue(state, session, "1 / 4", 0.25);
    SmokeValue(state, session, "17 % 5", 2.0);
    SmokeValue(state, session, "-17 % 5", -2.0);
    SmokeValue(state, session, "7.5 % 2", 1.5);
    SmokeValue(state, session, "x = 2 * (3 + 4)", 14.0);
    SmokeValue(state, session, "x + 1", 15.0);
    SmokeValue(state, session, "y = x / 7", 2.0);
    SmokeValue(state, session, "x = x + y", 16.0);
    SmokeValue(state, session, "sqrt(9)", 3.0);
    SmokeValue(state, session, "sqrt(2) * sqrt(2)", 2.0);
    SmokeValue(state, session, "abs(-4.5)", 4.5);
    SmokeValue(state, session, "min(3, 1 + 1)", 2.0);
    SmokeValue(state, session, "max(3, 1 + 1)", 3.0);
    SmokeValue(state, session, "sin(0)", 0.0);
    SmokeValue(state, session, "cos(0)", 1.0);
    SmokeValue(state, session, "sin(pi / 2)", 1.0);
    SmokeValue(state, session, "cos(pi)", -1.0);
    SmokeValue(state, session, "sin(pi / 6)", 0.5);
    SmokeValue(state, session, "e", kE);
    SmokeValue(state, session, "  \t 3 + 4 \n", 7.0);
    SmokeError(state, session, "", "expected expression, found end of expression",
               1u, true);
    SmokeError(state, session, "1 +",
               "expected expression, found end of expression", 4u, true);
    SmokeError(state, session, "1 / 0", "division by zero", 3u, true);
    SmokeError(state, session, "5 % 0", "modulo by zero", 3u, true);
    SmokeError(state, session, "2 $ 3", "unexpected character '$'", 3u, true);
    SmokeError(state, session, "foo(1)", "unknown function 'foo'", 1u, true);
    SmokeError(state, session, "bar + 1", "unknown variable 'bar'", 1u, true);
    SmokeError(state, session, "sqrt(-1)",
               "sqrt domain error: argument must be non-negative", 1u, true);
    SmokeError(state, session, "sqrt(1, 2)",
               "function 'sqrt' expects 1 argument, got 2", 1u, true);
    SmokeError(state, session, "min(1)",
               "function 'min' expects 2 arguments, got 1", 1u, true);
    SmokeError(state, session, "1 + * 2",
               "expected expression, found '*'", 5u, true);
    SmokeError(state, session, "(2 + 3",
               "expected ')' to match '(' at column 1", 7u, true);
    SmokeError(state, session, "pi = 3", "cannot assign to constant 'pi'", 1u,
               true);
    SmokeError(state, session, "1 2", "unexpected token number after expression",
               3u, true);
    SmokeError(state, session, "1.2.3", "invalid character in number literal",
               4u, true);
    SmokeError(state, session, "sqrt(1 2)",
               "expected ')' to close function call, found number", 8u, true);
    SmokeError(state, session, "x =",
               "expected expression, found end of expression", 4u, true);

    ftl::string deep;
    for (int i = 0; i < 200; ++i) {
        deep += '(';
    }
    deep += '1';
    for (int i = 0; i < 200; ++i) {
        deep += ')';
    }
    SmokeError(state, session, deep.c_str(), "nested too deeply", 0u, false);
    SmokeValue(state, session, "x", 16.0);

    ftl::string summary("smoke: ");
    (void)ftl::conv::Append(summary, state.Passed);
    summary += " passed, ";
    (void)ftl::conv::Append(summary, state.Failed);
    summary += " failed";
    ftl::print(summary.c_str());
    return state.Failed == 0u ? 0 : 1;
}

int RunBench(uint64_t iterations) {
    Session session;
    session.RecordHistory = false;
    const ftl::string expression(
        "sqrt(2) * (3 + 4) / 7 + min(1, 2) * max(3, 4) - abs(-5) + sin(pi / 6)");
    Diagnostic diag;
    double checksum = 0.0;
    double sample = 0.0;
    for (int warmup = 0; warmup < 16; ++warmup) {
        if (!Evaluate(session, expression, sample, diag)) {
            ftl::print(FormatDiagnostic(diag).c_str());
            return 1;
        }
    }
    const uint64_t start = ftl::time::now_ns();
    for (uint64_t i = 0; i < iterations; ++i) {
        double value = 0.0;
        if (!Evaluate(session, expression, value, diag)) {
            ftl::print(FormatDiagnostic(diag).c_str());
            return 1;
        }
        checksum += value;
        sample = value;
    }
    const uint64_t elapsed = ftl::time::now_ns() - start;
    const double avgNs = static_cast<double>(elapsed) /
                         static_cast<double>(iterations);
    const double opsPerSec =
        avgNs > 0.0 ? 1.0e9 / avgNs : 0.0;
    ftl::string line("bench: ");
    (void)ftl::conv::Append(line, iterations);
    line += " iterations, ";
    (void)ftl::conv::Append(line, avgNs);
    line += " ns/op, ";
    (void)ftl::conv::Append(line, opsPerSec);
    line += " ops/s, sample = ";
    line += FormatNumber(sample);
    line += ", checksum = ";
    line += FormatNumber(checksum);
    ftl::print(line.c_str());
    return 0;
}

int RunEval(const ftl::vector<const char*>& expressions) {
    Session session;
    int exitCode = 0;
    for (size_t i = 0; i < expressions.size(); ++i) {
        const ftl::string raw(expressions[i]);
        const ftl::string expression = TrimLine(raw.data(), raw.size());
        ftl::string output;
        bool ok = false;
        (void)RunExpression(session, expression, output, ok);
        ftl::print(output.c_str());
        if (!ok) {
            exitCode = 1;
        }
    }
    return exitCode;
}

int RunRepl() {
    Session session;
    const bool interactive = ftl::os::IsTerminal(1);
    char lineBuffer[kLineCapacity];
    for (;;) {
        if (interactive) {
            (void)ftl::console::Clear();
            RenderPanel(session);
            (void)ftl::console::Prompt("calc> ");
            (void)ftl::console::Flush();
        }
        size_t length = 0;
        if (!ftl::console::ReadLine(lineBuffer, kLineCapacity, &length)) {
            break;
        }
        const bool tooLong = length >= kLineCapacity - 1u;
        const ftl::string line = TrimLine(lineBuffer, length);
        if (line.empty()) {
            continue;
        }
        if (line == ":quit" || line == ":exit") {
            break;
        }
        if (line == ":help") {
            PrintHelp();
            continue;
        }
        if (line == ":history") {
            PrintHistory(session, kMaxHistory);
            continue;
        }
        if (line == ":vars") {
            PrintVariables(session);
            continue;
        }
        if (line == ":clear") {
            if (interactive) {
                (void)ftl::console::Clear();
            }
            continue;
        }
        if (line.data()[0] == ':') {
            ftl::string message("unknown command: ");
            message += line;
            ftl::print(message.c_str());
            continue;
        }
        if (tooLong) {
            ftl::print("error: input line is too long");
            continue;
        }
        ftl::string output;
        bool ok = false;
        (void)RunExpression(session, line, output, ok);
        if (ok) {
            ftl::string message("= ");
            message += output;
            ftl::print(message.c_str());
        } else {
            ftl::print(output.c_str());
        }
    }
    if (interactive) {
        (void)ftl::console::Flush();
    }
    return 0;
}

// ---------------------------------------------------------------------------
// CLI and orchestration
// ---------------------------------------------------------------------------

struct Options {
    bool ShowHelp = false;
    bool Smoke = false;
    bool Bench = false;
    uint64_t BenchIterations = 0;
    ftl::vector<const char*> EvalExpressions;
    ftl::string Error;
};

bool ParseOptions(int argc, char** argv, Options& options) {
    for (int i = 1; i < argc; ++i) {
        const char* arg = argv[i];
        if (arg == nullptr) {
            continue;
        }
        if (ftl::cstr::Cmp(arg, "--smoke") == 0) {
            options.Smoke = true;
        } else if (ftl::cstr::Cmp(arg, "--help") == 0 ||
                   ftl::cstr::Cmp(arg, "-h") == 0) {
            options.ShowHelp = true;
        } else if (ftl::cstr::Cmp(arg, "--eval") == 0) {
            if (i + 1 >= argc || argv[i + 1] == nullptr) {
                options.Error = "--eval requires an expression argument";
                return false;
            }
            ++i;
            if (!options.EvalExpressions.push_back(argv[i])) {
                options.Error = "out of memory";
                return false;
            }
        } else if (ftl::cstr::Cmp(arg, "--bench") == 0) {
            if (i + 1 >= argc || argv[i + 1] == nullptr) {
                options.Error = "--bench requires an iteration count";
                return false;
            }
            ++i;
            uint64_t iterations = 0;
            if (!ftl::conv::TryParse<uint64_t>(argv[i], &iterations) ||
                iterations == 0u) {
                options.Error = "--bench expects a positive integer";
                return false;
            }
            options.Bench = true;
            options.BenchIterations = iterations;
        } else {
            options.Error = "unknown option: ";
            options.Error += arg;
            return false;
        }
    }
    return true;
}

struct AppContext {
    int Argc = 0;
    char** Argv = nullptr;
};

int Run(AppContext& context) {
    Options options;
    if (!ParseOptions(context.Argc, context.Argv, options)) {
        ftl::print(options.Error.c_str());
        PrintUsage();
        return 2;
    }
    if (options.ShowHelp) {
        PrintUsage();
        return 0;
    }
    if (options.Smoke) {
        return RunSmoke();
    }
    if (options.Bench) {
        return RunBench(options.BenchIterations);
    }
    if (!options.EvalExpressions.empty()) {
        return RunEval(options.EvalExpressions);
    }
    return RunRepl();
}

} // namespace calc

int main(int argc, char** argv) {
    calc::AppContext context;
    context.Argc = argc;
    context.Argv = argv;
    return calc::Run(context);
}
