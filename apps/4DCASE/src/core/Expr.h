// 4D CASE — typed-value expressions: "25", "1 in + 3mm", "w*2", "45 deg", "pi/4 rad".
// Lengths evaluate to mm, angles to degrees. Bare numbers use the current unit.
#pragma once
#include <string>
#include <map>

namespace c4d {

enum class ExprKind { Length, Angle, Scalar };

struct Expr {
    // user parameters (name -> value in internal units)
    static std::map<std::string, double>& params();
    static bool eval(const std::string& text, ExprKind kind, double& out, std::string* err = nullptr);
};

} // namespace c4d
