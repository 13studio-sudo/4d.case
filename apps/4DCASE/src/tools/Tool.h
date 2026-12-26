// 4D CASE — tool framework. Every toolbar command is a ToolDef; interactive
// commands create a Tool that receives viewport input, draws overlays and a
// command dialog (typed values everywhere), and commits a feature on OK.
#pragma once
#include <string>
#include <vector>
#include <memory>
#include <functional>
#include "core/Json.h"
#include "core/Expr.h"
#include "render/Renderer.h"
#include "imgui.h"

namespace c4d {

class App;
class Tool;

struct ToolDef {
    std::string id, label, ws, group, sub, icon, key;
    std::string tip;
    bool implemented = true;
    bool sepAfter = false;
    std::function<std::unique_ptr<Tool>()> make;   // interactive tool
    std::function<void(App&)> action;              // or an instant action
    std::string groupKey() const { return ws + "/" + group; }
};

std::vector<ToolDef>& toolDefs();
const ToolDef* findTool(const std::string& id);
std::vector<std::string> toolGroups(const std::string& ws);           // ordered group names
std::vector<std::string> defaultPinned(const std::string& groupKey);
void registerTools();

struct ViewInput {
    double mx = 0, my = 0;              // viewport pixels
    bool inside = false;
    bool clicked = false, dbl = false, released = false, down = false;
    bool rclicked = false;
    bool dragStart = false, dragging = false, dragEnd = false;
    double dragX0 = 0, dragY0 = 0;
    bool shift = false, ctrl = false, alt = false;
    Sel hover;
    bool hasPos = false; V3 pos;        // 3D point under cursor (depth buffer)
    V3 rayO, rayD;
};

class Tool {
public:
    const ToolDef* def = nullptr;
    bool done = false;
    virtual ~Tool() {}
    virtual void begin(App&) {}
    virtual void end(App&) {}
    virtual unsigned pickMask(App&) { return PM_Model; }
    virtual bool showProfiles(App&) { return false; }
    virtual bool selects() { return true; }                    // default click-selection active
    virtual bool usesGizmo() { return false; }                 // draws an ImGuizmo manipulator
    virtual bool onClick(App&, const ViewInput&) { return false; }
    virtual void onMove(App&, const ViewInput&) {}
    virtual bool onDrag(App&, const ViewInput&) { return false; }   // true = consumed
    virtual bool onKey(App&, ImGuiKey) { return false; }
    virtual void overlay(App&, ImDrawList*, DrawCtx&) {}
    virtual bool hasPanel() { return true; }
    virtual void panel(App&) {}
    virtual void onSelection(App&) {}
    virtual bool ok(App&) { return true; }                     // true -> close tool
    virtual void cancel(App&) {}
    virtual std::string status() { return ""; }                // hint line
    virtual bool idle() { return true; }                       // not in the middle of an operation
    virtual bool undoKeepsTool() { return false; }             // form: undo / redo steps back inside this tool
    virtual bool wantsDigits() { return true; }                // typed digits go to the panel (form: else 1/2/3 = smooth preview)
    virtual bool allowDblDim() { return idle(); }              // a double-click on a sketch curve may dimension it now
    virtual void resetDraft(App&) {}                           // drop a half-placed shape (before a double-click dimension)
    virtual const ModelState* preview() { return nullptr; }
    virtual std::set<int> tinted() { return {}; }
    std::string title() const { return def ? def->label : std::string("Tool"); }
};

// ---------------- command-dialog widgets (typed values + expressions)
namespace W {
bool length(const char* label, json& p, const char* key, double def = 0);
bool angle(const char* label, json& p, const char* key, double def = 0);
bool number(const char* label, json& p, const char* key, double def = 0);
bool check(const char* label, json& p, const char* key, bool def = false);
bool combo(const char* label, json& p, const char* key, const std::vector<std::pair<std::string, std::string>>& items);
bool selButton(const char* label, int count, bool active);
void hint(const char* text);
// type-ahead: digits typed while a tool panel is open go into its first number field (no click needed)
void typeAhead(char c);
void panelBegin();
void panelEnd();
}

} // namespace c4d
