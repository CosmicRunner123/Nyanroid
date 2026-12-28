#include "nyan/luca/script_expression.hpp"

#include <algorithm>

namespace nyan::luca {

namespace {

int32_t wrap(uint32_t value) { return static_cast<int32_t>(value); }
uint32_t bits(int32_t value) { return static_cast<uint32_t>(value); }

enum class Token : uint8_t {  // the exe's 10 to 0x1f
    End, Plus, Minus, Times, Over, Modulo, Open, Close, Equal, NotEqual, Less, Greater, LessEqual, GreaterEqual, Both, Either,
    Not, Value, And, Or, Left, Right,
};

class Parser {
public:
    Parser(std::string_view text, const std::function<int32_t(int32_t)>& read, const std::function<void(const char*)>& log)
        : text_(text), read_(read), log_(log) {}

    // 0x44ca20.
    int32_t low() {
        int32_t a = high();
        while (true) {
            switch (token_) {
                case Token::Plus: a = wrap(bits(a) + bits(high())); break;
                case Token::Minus: a = wrap(bits(a) - bits(high())); break;
                case Token::Equal: a = a == high(); break;
                case Token::NotEqual: a = a != high(); break;
                case Token::Less: a = a < high(); break;
                case Token::Greater: a = a > high(); break;
                case Token::LessEqual: a = a <= high(); break;
                case Token::GreaterEqual: a = a >= high(); break;
                default: return a;
            }
        }
    }

private:
    void say(const char* what) const {
        if (log_) log_(what);
    }
    char at(size_t place) const { return place < text_.size() ? text_[place] : '\0'; }

    // 0x44cb40.
    int32_t high() {
        int32_t a = operand();
        while (true) {
            const Token op = token_;
            switch (op) {
                case Token::Times: case Token::Over: case Token::Modulo: case Token::Both: case Token::Either:
                case Token::And: case Token::Or: case Token::Left: case Token::Right: break;
                default: return a;
            }
            const int32_t b = operand();
            switch (op) {
                case Token::Times: a = wrap(bits(a) * bits(b)); break;
                case Token::Over: case Token::Modulo:
                    // The exe divides all the same and ends there; 0 lets the game go on.
                    if (b == 0) say("division by 0");
                    if (b == 0) a = 0;
                    else if (b == -1) a = op == Token::Over ? wrap(0u - bits(a)) : 0;
                    else a = op == Token::Over ? a / b : a % b;
                    break;
                case Token::Both: a = a != 0 && b != 0; break;
                case Token::Either: a = a != 0 || b != 0; break;
                case Token::And: a &= b; break;
                case Token::Or: a |= b; break;
                case Token::Left: a = wrap(bits(a) << (bits(b) & 31u)); break;
                default: a >>= bits(b) & 31u; break;
            }
        }
    }

    int32_t bracket() {
        const int32_t v = low();
        if (token_ != Token::Close) say("a bracket is not closed");
        return v;
    }

    int32_t operand() {
        take();
        if (token_ != Token::Open) return signedOperand();
        const int32_t v = bracket();
        take();
        return v;
    }

    // 0x44d330. Without an operand behind the sign the value is 0, and the sign still counts: "!" is 1.
    int32_t signedOperand() {
        const Token sign = token_;
        if (sign == Token::Plus || sign == Token::Minus || sign == Token::Not) take();
        int32_t v = 0;
        if (token_ == Token::Open) {
            v = bracket();
            take();
        } else if (token_ == Token::Value) {
            v = value_;
            take();
        }
        if (sign == Token::Minus) return wrap(0u - bits(v));
        if (sign == Token::Not) return v == 0;
        return v;
    }

    void is(Token token, size_t length) {
        token_ = token;
        at_ += length;
    }

    // 0x44cf30.
    void take() {
        const char c = at(at_), next = at(at_ + 1);
        switch (c) {
            case '\0': case ',': token_ = Token::End; return;  // it stays there
            case '!': return next == '=' ? is(Token::NotEqual, 2) : is(Token::Not, 1);
            case '#': case '?': return variable(c == '?');
            case '%': return is(Token::Modulo, 1);
            case '&': return next == '&' ? is(Token::Both, 2) : is(Token::And, 1);
            case '(': return is(Token::Open, 1);
            case ')': return is(Token::Close, 1);
            case '*': return is(Token::Times, 1);
            case '+': return is(Token::Plus, 1);
            case '-': return is(Token::Minus, 1);
            case '/': return is(Token::Over, 1);
            case '<':
                if (next == '=') return is(Token::LessEqual, 2);
                if (next == '>') return is(Token::NotEqual, 2);
                return next == '<' ? is(Token::Left, 2) : is(Token::Less, 1);
            case '=':
                if (next == '=') return is(Token::Equal, 2);
                if (next == '>') return is(Token::GreaterEqual, 2);
                if (next == '<') return is(Token::LessEqual, 2);
                say("a single =");
                at_ += 2;  // the token before it stays
                return;
            case '>':
                if (next == '=') return is(Token::GreaterEqual, 2);
                if (next == '<') return is(Token::NotEqual, 2);
                return next == '>' ? is(Token::Right, 2) : is(Token::Greater, 1);
            case '|': return next == '|' ? is(Token::Either, 2) : is(Token::Or, 1);
            default: break;
        }
        // Any other character is taken for a digit.
        value_ = static_cast<signed char>(c) - '0';
        ++at_;
        for (; at(at_) >= '0' && at(at_) <= '9'; ++at_) value_ = wrap(bits(value_) * 10u + static_cast<uint32_t>(at(at_) - '0'));
        token_ = Token::Value;
    }

    // "#12" or "#12[...]": what the brackets hold is worked out for itself and added.
    void variable(bool asFlag) {
        const size_t start = ++at_;
        at_ = std::min(text_.find_first_of("[+-*/%()=!<>&|,\n", at_), text_.size());
        uint32_t number = 0;
        for (size_t i = start; i < at_ && text_[i] >= '0' && text_[i] <= '9'; ++i) number = number * 10 + static_cast<uint32_t>(text_[i] - '0');
        if (at(at_) == '[') {
            const size_t from = ++at_;
            for (int depth = 1; at_ < text_.size(); ++at_) {
                if (text_[at_] == '[') ++depth;
                else if (text_[at_] == ']' && --depth == 0) break;
            }
            number += bits(Parser(text_.substr(from, at_ - from), read_, log_).low());
            if (at_ < text_.size()) ++at_;
        }
        value_ = read_ ? read_(wrap(number)) : 0;
        if (asFlag) value_ = value_ != 0;
        token_ = Token::Value;
    }

    std::string_view text_;
    const std::function<int32_t(int32_t)>& read_;
    const std::function<void(const char*)>& log_;
    size_t at_ = 0;
    Token token_ = Token::End;
    int32_t value_ = 0;
};

}  // namespace

int32_t evaluateTwoRanks(std::string_view text, const std::function<int32_t(int32_t)>& read,
                         const std::function<void(const char*)>& log) {
    return Parser(text, read, log).low();
}

}  // namespace nyan::luca
