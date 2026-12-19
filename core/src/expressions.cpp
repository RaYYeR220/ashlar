#include "expressions.h"

#include <ashlar/js.h>
#include <ashlar/library.h>

#include <memory>
#include <string>

namespace ashlar::detail {

bool isComponentCall(const Ast& node) noexcept {
    return node.kind == AstKind::Comp && !node.atCall && !isBuiltinCall(node.text) && !isReservedCall(node.text);
}

namespace {

enum Prec : int {
    kTernary = 1,
    kOr = 2,
    kAnd = 3,
    kEquality = 4,
    kCompare = 5,
    kAdditive = 6,
    kMultiplicative = 7,
    kUnary = 8,
    kPostfix = 9,
};

class ExpressionParser {
public:
    explicit ExpressionParser(const std::vector<Token>& tokens) : tokens_(tokens) {}

    AstPtr run() { return expr(0); }

    /// Calls in the order their names appear, which is pre-order: the order ids are given in.
    const std::vector<Ast*>& calls() const { return calls_; }

private:
    const Token& cur() const { return pos_ < tokens_.size() ? tokens_[pos_] : eof_; }
    const Token& peek(std::size_t ahead) const {
        return pos_ + ahead < tokens_.size() ? tokens_[pos_ + ahead] : eof_;
    }
    void advance() { ++pos_; }
    void eat(Tok t) {
        if (cur().type == t) ++pos_;
    }

    static int infixPrec(Tok t) {
        switch (t) {
            case Tok::Question: return kTernary;
            case Tok::Or: return kOr;
            case Tok::And: return kAnd;
            case Tok::EqEq: case Tok::NotEq: return kEquality;
            case Tok::Greater: case Tok::Less: case Tok::GreaterEq: case Tok::LessEq: return kCompare;
            case Tok::Plus: case Tok::Minus: return kAdditive;
            case Tok::Star: case Tok::Slash: case Tok::Percent: return kMultiplicative;
            case Tok::Dot: case Tok::LBrack: return kPostfix;
            default: return 0;
        }
    }

    AstPtr expr(int minPrec) {
        AstPtr left = prefix();
        while (infixPrec(cur().type) > minPrec) left = infix(std::move(left));
        return left;
    }

    AstPtr prefix() {
        const Token& tok = cur();
        switch (tok.type) {
            case Tok::Str: advance(); return ast::str(tok.text);
            case Tok::Num: advance(); return ast::num(tok.number);
            case Tok::True: advance(); return ast::boolean(true);
            case Tok::False: advance(); return ast::boolean(false);
            case Tok::Null: advance(); return ast::null();
            case Tok::LBrack: return array();
            case Tok::LBrace: return object();
            case Tok::StateVar: {
                std::string name = tok.text;
                advance();
                if (cur().type == Tok::Equals) {
                    advance();
                    return ast::assign(std::move(name), expr(0));
                }
                return ast::stateRef(std::move(name));
            }
            case Tok::Type: {
                // Built-ins need their `@`; only Action works without it.
                if (peek(1).type == Tok::LParen && (!isBuiltinCall(tok.text) || tok.text == "Action")) return call(false);
                std::string name = tok.text;
                advance();
                return ast::ref(std::move(name));
            }
            case Tok::AtCall: {
                if (peek(1).type == Tok::LParen) return call(true);
                std::string name = tok.text;
                advance();
                return ast::ref(std::move(name));
            }
            case Tok::Ident: {
                std::string name = tok.text;
                advance();
                return ast::ref(std::move(name));
            }
            case Tok::Not: advance(); return ast::unary(Op::Not, expr(kUnary));
            case Tok::Minus: advance(); return ast::unary(Op::Neg, expr(kUnary));
            case Tok::LParen: {
                advance();
                AstPtr inner = expr(0);
                eat(Tok::RParen);
                return inner;
            }
            default:
                advance();  // a token that starts nothing reads as null
                return ast::null();
        }
    }

    AstPtr binary(Op op, int prec, AstPtr left) {
        advance();
        AstPtr right = expr(prec);
        return ast::binOp(op, std::move(left), std::move(right));
    }

    // Object keys and member fields: names, strings, numbers and component names; `$name`
    // drops its `$`; any other token reads as "?".
    std::string keyText() {
        const Token& t = cur();
        advance();
        switch (t.type) {
            case Tok::Ident: case Tok::Type: case Tok::Str: return t.text;
            case Tok::Num: return js::numberToString(t.number);
            case Tok::StateVar: return t.text.substr(1);
            default: return "?";
        }
    }

    AstPtr infix(AstPtr left) {
        switch (cur().type) {
            case Tok::Plus: return binary(Op::Add, kAdditive, std::move(left));
            case Tok::Minus: return binary(Op::Sub, kAdditive, std::move(left));
            case Tok::Star: return binary(Op::Mul, kMultiplicative, std::move(left));
            case Tok::Slash: return binary(Op::Div, kMultiplicative, std::move(left));
            case Tok::Percent: return binary(Op::Mod, kMultiplicative, std::move(left));
            case Tok::EqEq: return binary(Op::Eq, kEquality, std::move(left));
            case Tok::NotEq: return binary(Op::NotEq, kEquality, std::move(left));
            case Tok::Greater: return binary(Op::Greater, kCompare, std::move(left));
            case Tok::Less: return binary(Op::Less, kCompare, std::move(left));
            case Tok::GreaterEq: return binary(Op::GreaterEq, kCompare, std::move(left));
            case Tok::LessEq: return binary(Op::LessEq, kCompare, std::move(left));
            case Tok::And: return binary(Op::And, kAnd, std::move(left));
            case Tok::Or: return binary(Op::Or, kOr, std::move(left));
            case Tok::Question: {
                advance();
                AstPtr then = expr(0);
                eat(Tok::Colon);
                AstPtr otherwise = expr(0);  // right-associative
                return ast::ternary(std::move(left), std::move(then), std::move(otherwise));
            }
            case Tok::Dot: {
                advance();
                return ast::member(std::move(left), keyText());
            }
            case Tok::LBrack: {
                advance();
                AstPtr index = expr(0);
                eat(Tok::RBrack);
                return ast::index(std::move(left), std::move(index));
            }
            default: return left;
        }
    }

    AstPtr call(bool atCall) {
        auto node = std::make_shared<Ast>();
        node->kind = AstKind::Comp;
        node->text = cur().text;
        node->atCall = atCall && !isBuiltinCall(node->text);
        calls_.push_back(node.get());
        advance();
        eat(Tok::LParen);
        while (cur().type != Tok::RParen && cur().type != Tok::Eof) {
            node->children.push_back(expr(0));
            if (cur().type == Tok::Comma) advance();
        }
        eat(Tok::RParen);
        return node;
    }

    AstPtr array() {
        advance();
        std::vector<AstPtr> items;
        while (cur().type != Tok::RBrack && cur().type != Tok::Eof) {
            items.push_back(expr(0));
            if (cur().type == Tok::Comma) advance();
        }
        eat(Tok::RBrack);
        return ast::arr(std::move(items));
    }

    AstPtr object() {
        advance();
        std::vector<std::string> keys;
        std::vector<AstPtr> values;
        while (cur().type != Tok::RBrace && cur().type != Tok::Eof) {
            keys.push_back(keyText());
            eat(Tok::Colon);
            values.push_back(expr(0));
            if (cur().type == Tok::Comma) advance();
        }
        eat(Tok::RBrace);
        return ast::obj(std::move(keys), std::move(values));
    }

    const std::vector<Token>& tokens_;
    std::size_t pos_ = 0;
    Token eof_{};
    std::vector<Ast*> calls_;
};

}  // namespace

AstPtr parseExpression(const std::vector<Token>& tokens, std::string_view statementId) {
    ExpressionParser parser(tokens);
    AstPtr root = parser.run();
    if (!statementId.empty()) {
        // The nodes were created by this parser and are not shared yet: stamp them in place.
        int n = 0;
        for (Ast* node : parser.calls()) {
            if (!isComponentCall(*node)) continue;
            node->componentId = node == root.get() ? std::string(statementId)
                                                   : std::string(statementId) + "." + std::to_string(n++);
        }
    }
    return root;
}

}  // namespace ashlar::detail
