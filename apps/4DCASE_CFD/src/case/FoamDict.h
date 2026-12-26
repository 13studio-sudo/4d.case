// 4D CASE CFD - a forgiving reader for OpenFOAM dictionaries (enough to import a case)
#pragma once
#include "../geom/Vec.h"
#include <string>
#include <vector>
#include <memory>

struct FoamNode {
    std::string key;
    std::string value;                    // raw text of a leaf entry (without the ';')
    std::vector<std::unique_ptr<FoamNode>> children;
    bool isDict = false;

    const FoamNode* find(const std::string& k) const;   // direct child; also matches quoted regex keys literally
    const FoamNode* path(const std::string& slashPath) const;  // "a/b/c"
    std::string str(const std::string& k, const std::string& def = "") const;
    double num(const std::string& k, double def) const;
    V3 vec(const std::string& k, V3 def) const;
    std::vector<double> numbers() const;  // every number in value
};

// Parse text. #include / #includeEtc lines are skipped; #include "x" files can be resolved by caller.
std::unique_ptr<FoamNode> parseFoamDict(const std::string& text);
std::unique_ptr<FoamNode> parseFoamFile(const std::string& path);   // also inlines #include "file" relative to the file
std::vector<double> numbersIn(const std::string& s);
