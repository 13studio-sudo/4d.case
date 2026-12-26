// 4D CASE — tool factories (implemented in SketchTools / SolidTools / FormTools).
#pragma once
#include <memory>
#include <string>
#include "tools/Tool.h"

namespace c4d {
class App;
std::unique_ptr<Tool> makeSketchTool(const std::string& kind);
std::unique_ptr<Tool> makeCanvasTool();
std::unique_ptr<Tool> makeSketchCreate();
std::unique_ptr<Tool> makeFeatureTool(const std::string& kind);
std::unique_ptr<Tool> makeMoveTool(bool rotateFirst = false);
void formSelectLoop(App& app, const Sel& edge, bool ring, bool add);
// move / rotate gizmo look (theme colours, UI scale) and the Shift step snap for the gizmo being dragged
void gizmoStyle();
const float* gizmoSnap(float out[3]);
std::unique_ptr<Tool> makeAppearanceTool();
std::unique_ptr<Tool> makeInspectTool(const std::string& kind);
std::unique_ptr<Tool> makeFormTool(const std::string& kind);
void sketchToggleConstruction(App& a);
void deleteSelection(App& a);
void deriveFromOtherTab(App& a);
void formConvert(App& a, bool classA = false);
bool sketchDragHandler(App& a, const ViewInput& in);   // drag points/curves in sketch mode
bool sketchQuickDim(App& a, const std::vector<Sel>& refs);   // dimension 1-2 sketch items now and open the value box
std::string toolForFeature(const std::string& type, const json& p);
}
