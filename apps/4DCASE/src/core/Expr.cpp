#include "core/Expr.h"
#include "core/Settings.h"
#include "core/Util.h"
#include <cmath>
#include <cctype>
#include <stdexcept>

namespace c4d {

std::map<std::string, double>& Expr::params() { static std::map<std::string, double> p; return p; }

namespace {
struct Parser {
    const std::string& s; size_t i = 0; ExprKind kind; int depth = 0;
    struct Deep { int& d; Deep(int& x) : d(x) { if (++d > 200) { --d; throw std::runtime_error("too many brackets or signs"); } } ~Deep() { --d; } };      // each level uses the stack
    Parser(const std::string& str, ExprKind k) : s(str), kind(k) {}
    void ws() { while (i < s.size() && isspace((unsigned char)s[i])) ++i; }
    bool eat(char c) { ws(); if (i < s.size() && s[i] == c) { ++i; return true; } return false; }
    double expr() {
        double v = term();
        for (;;) { if (eat('+')) v += term(); else if (eat('-')) v -= term(); else return v; }
    }
    double term() {
        double v = power();
        for (;;) {
            if (eat('*')) v *= power();
            else if (eat('/')) { double d = power(); if (d == 0) throw std::runtime_error("division by zero"); v /= d; }
            else return v;
        }
    }
    double power() { Deep k(depth); double b = unary(); if (eat('^')) return std::pow(b, power()); return b; }
    double unary() { Deep k(depth); if (eat('-')) return -unary(); if (eat('+')) return unary(); return primary(); }
    // scale factor of a unit suffix in internal units; 0 when not a unit
    double unitScale(const std::string& u) {
        std::string l = lower(u);
        if (kind == ExprKind::Angle) {
            if (l == "deg" || l == "d") return 1.0;
            if (l == "rad") return 180.0 / M_PI;
            return 0;
        }
        if (l == "mm" || l == "cm" || l == "m" || l == "in" || l == "ft" || l == "um") return unitToMM(l);
        return 0;
    }
    double primary() {
        ws();
        if (eat('(')) { double v = expr(); if (!eat(')')) throw std::runtime_error("missing ')'"); return v; }
        if (i < s.size() && (isdigit((unsigned char)s[i]) || s[i] == '.')) {
            size_t st = i;
            while (i < s.size() && (isdigit((unsigned char)s[i]) || s[i] == '.')) ++i;
            if (i < s.size() && (s[i] == 'e' || s[i] == 'E') && i + 1 < s.size() &&
                (isdigit((unsigned char)s[i + 1]) || s[i + 1] == '-' || s[i + 1] == '+')) {
                ++i; if (s[i] == '-' || s[i] == '+') ++i;
                while (i < s.size() && isdigit((unsigned char)s[i])) ++i;
            }
            double v = std::stod(s.substr(st, i - st));
            // optional unit suffix
            size_t save = i; ws();
            size_t us = i;
            while (i < s.size() && (isalpha((unsigned char)s[i]) || s[i] == '"' || s[i] == '\'')) ++i;
            std::string u = s.substr(us, i - us);
            if (u == "\"") u = "in"; if (u == "'") u = "ft";
            double sc = u.empty() ? 0 : unitScale(u);
            if (sc > 0) return v * sc;
            i = save;
            if (kind == ExprKind::Length) return v * unitToMM(S().units);
            return v;
        }
        if (i < s.size() && (isalpha((unsigned char)s[i]) || s[i] == '_')) {
            size_t st = i;
            while (i < s.size() && (isalnum((unsigned char)s[i]) || s[i] == '_')) ++i;
            std::string id = s.substr(st, i - st);
            std::string l = lower(id);
            if (eat('(')) {
                double a = expr(); if (!eat(')')) throw std::runtime_error("missing ')'");
                double r = a * M_PI / 180.0;  // trig args in degrees
                if (l == "sin") return std::sin(r); if (l == "cos") return std::cos(r); if (l == "tan") return std::tan(r);
                if (l == "sqrt") return std::sqrt(a); if (l == "abs") return std::fabs(a);
                if (l == "round") return std::round(a); if (l == "floor") return std::floor(a); if (l == "ceil") return std::ceil(a);
                throw std::runtime_error("unknown function " + id);
            }
            if (l == "pi") return kind == ExprKind::Angle ? 180.0 : M_PI;
            auto& P = Expr::params();
            auto it = P.find(id);
            if (it != P.end()) return it->second;
            throw std::runtime_error("unknown name '" + id + "'");
        }
        throw std::runtime_error("unexpected input");
    }
};
}

bool Expr::eval(const std::string& text, ExprKind kind, double& out, std::string* err) {
    std::string t = trim(text);
    if (t.empty()) { if (err) *err = "empty"; return false; }
    try {
        Parser p(t, kind);
        double v = p.expr();
        p.ws();
        if (p.i != t.size()) throw std::runtime_error("unexpected '" + t.substr(p.i) + "'");
        if (!std::isfinite(v)) throw std::runtime_error("not finite");
        out = v; return true;
    } catch (std::exception& e) {
        if (err) *err = e.what();
        return false;
    }
}

} // namespace c4d
