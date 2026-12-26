#include "FoamDict.h"
#include "../app/Util.h"
#include <cstdlib>

static std::string stripComments(const std::string& s) {
    std::string r;
    r.reserve(s.size());
    size_t i = 0;
    bool inStr = false;
    while (i < s.size()) {
        char c = s[i];
        if (inStr) { r += c; if (c == '"') inStr = false; ++i; continue; }
        if (c == '"') { inStr = true; r += c; ++i; continue; }
        if (c == '/' && i + 1 < s.size() && s[i + 1] == '/') { while (i < s.size() && s[i] != '\n') ++i; continue; }
        if (c == '/' && i + 1 < s.size() && s[i + 1] == '*') {
            size_t e = s.find("*/", i + 2);
            i = (e == std::string::npos) ? s.size() : e + 2;
            r += ' ';
            continue;
        }
        r += c; ++i;
    }
    return r;
}

namespace {
struct Parser {
    const std::string& s;
    size_t i = 0;
    explicit Parser(const std::string& t) : s(t) {}
    void ws() { while (i < s.size() && isspace((unsigned char)s[i])) ++i; }
    std::string word() {
        ws();
        size_t b = i;
        if (i < s.size() && s[i] == '"') {
            ++i;
            while (i < s.size() && s[i] != '"') ++i;
            ++i;
            return s.substr(b, i - b);
        }
        // a key may be a parenthesised regex like (front|back)
        if (i < s.size() && s[i] == '(') {
            int depth = 0;
            while (i < s.size()) { if (s[i] == '(') ++depth; else if (s[i] == ')') { if (--depth == 0) { ++i; break; } } ++i; }
            return s.substr(b, i - b);
        }
        while (i < s.size() && !isspace((unsigned char)s[i]) && s[i] != '{' && s[i] != '}' && s[i] != ';' && s[i] != '(') ++i;
        return s.substr(b, i - b);
    }
    // value up to the ';' at depth 0 (parentheses / brackets / braces balanced)
    std::string value() {
        size_t b = i;
        int depth = 0;
        bool inStr = false;
        while (i < s.size()) {
            char c = s[i];
            if (inStr) { if (c == '"') inStr = false; ++i; continue; }
            if (c == '"') inStr = true;
            else if (c == '(' || c == '[' || c == '{') ++depth;
            else if (c == ')' || c == ']' || c == '}') { if (depth == 0) break; --depth; }
            else if (c == ';' && depth == 0) break;
            ++i;
        }
        std::string v = util::trim(s.substr(b, i - b));
        if (i < s.size() && s[i] == ';') ++i;
        return v;
    }
    void parseBody(FoamNode& n) {
        while (true) {
            ws();
            if (i >= s.size()) return;
            if (s[i] == '}') { ++i; return; }
            if (s[i] == ';') { ++i; continue; }
            if (s[i] == '#') {  // directive: skip the line
                while (i < s.size() && s[i] != '\n') ++i;
                continue;
            }
            std::string k = word();
            if (k.empty()) { ++i; continue; }
            ws();
            auto c = std::make_unique<FoamNode>();
            c->key = k;
            if (i < s.size() && s[i] == '{') {
                ++i;
                c->isDict = true;
                parseBody(*c);
            } else {
                c->value = value();
            }
            n.children.push_back(std::move(c));
        }
    }
};
}  // namespace

std::unique_ptr<FoamNode> parseFoamDict(const std::string& text) {
    std::string t = stripComments(text);
    auto root = std::make_unique<FoamNode>();
    root->isDict = true;
    Parser p(t);
    p.parseBody(*root);
    return root;
}

std::unique_ptr<FoamNode> parseFoamFile(const std::string& path) {
    bool ok = false;
    std::string text = util::readText(path, &ok);
    if (!ok) return nullptr;
    // inline #include "file" (one level deep is enough for case files)
    std::string out;
    for (const std::string& line : util::split(text, '\n')) {
        std::string t = util::trim(line);
        if (util::startsWith(t, "#include ") && t.find('"') != std::string::npos) {
            size_t a = t.find('"'), b = t.rfind('"');
            std::string inc = util::join(util::parent(path), t.substr(a + 1, b - a - 1));
            bool ok2 = false;
            std::string it = util::readText(inc, &ok2);
            if (ok2) { out += it; out += "\n"; continue; }
        }
        out += line;
        out += "\n";
    }
    return parseFoamDict(out);
}

static std::string unq(const std::string& s) {
    return (s.size() >= 2 && s.front() == '"' && s.back() == '"') ? s.substr(1, s.size() - 2) : s;
}

const FoamNode* FoamNode::find(const std::string& k) const {
    for (auto& c : children)
        if (c->key == k || unq(c->key) == k) return c.get();
    return nullptr;
}
const FoamNode* FoamNode::path(const std::string& p) const {
    const FoamNode* n = this;
    for (const std::string& part : util::split(p, '/')) {
        if (!n) return nullptr;
        n = n->find(part);
    }
    return n;
}
std::string FoamNode::str(const std::string& k, const std::string& def) const {
    const FoamNode* n = path(k);
    return n ? unq(n->value) : def;
}
std::vector<double> numbersIn(const std::string& s) {
    std::vector<double> r;
    const char* p = s.c_str();
    while (*p) {
        if (isdigit((unsigned char)*p) || ((*p == '-' || *p == '+' || *p == '.') && (isdigit((unsigned char)p[1]) || p[1] == '.'))) {
            // do not split identifiers like "level5"
            if (p > s.c_str() && (isalpha((unsigned char)p[-1]) || p[-1] == '_')) { ++p; continue; }
            char* e;
            double v = strtod(p, &e);
            if (e != p) { r.push_back(v); p = e; continue; }
        }
        ++p;
    }
    return r;
}
std::vector<double> FoamNode::numbers() const { return numbersIn(value); }
double FoamNode::num(const std::string& k, double def) const {
    const FoamNode* n = path(k);
    if (!n) return def;
    auto v = n->numbers();
    return v.empty() ? def : v.back();
}
V3 FoamNode::vec(const std::string& k, V3 def) const {
    const FoamNode* n = path(k);
    if (!n) return def;
    auto v = n->numbers();
    if (v.size() < 3) return def;
    size_t o = v.size() - 3;
    return V3((float)v[o], (float)v[o + 1], (float)v[o + 2]);
}
