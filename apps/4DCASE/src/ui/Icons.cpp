// 4D CASE — minimalist two-tone vector icons, drawn procedurally so they scale
// with the UI. Each icon is a tiny script on a 16x16 grid:
//   L line/polyline  Q closed polygon  G filled polygon  R rect  F filled rect
//   C circle  D dot  E ellipse  A arc(cx cy r a0 a1)  B elliptic arc(cx cy rx ry a0 a1)
//   S smooth curve through points  K dashed polyline  M solid rect
//   H arrow head(tip dir)  W arc with an arrow head at a1(cx cy r a0 a1)  Y eye outline  ! warning sign
//   O disc at the back(cx cy r)  X hexagon(cx cy r k: corners at k * r)  * gear  # grid(n x n equal cells)
// Upper-case = neutral stroke, lower-case = accent stroke. Drawn in order: what is behind comes first.
// Control points sit on whole pixels, so lines that share a point are joined; heads are filled and pointed.
#include "ui/UI.h"
#include <map>
#include <sstream>
#include <cmath>
#include <vector>
#include <algorithm>

namespace c4d {
namespace ui {

#define CUBE "Q2 5 8 2 14 5 14 11 8 14 2 11;L2 5 8 8 14 5;L8 8 8 14"
#define PLANE "Q1 11 8 14 15 11 8 8"
#define DOTS ";d2 5 1;d8 2 1;d14 5 1;d8 8 1;d2 11 1;d14 11 1;d8 14 1"
#define CYL "E8 4 6 2;L2 4 2 12;L14 4 14 12;B8 12 6 2 180 360"
#define SLOT "A4 8 4 90 270;A12 8 4 -90 90;L4 4 12 4;L4 12 12 12"

static const std::map<std::string, const char*>& icons() {
    static const std::map<std::string, const char*> m = {
        // ---- sketch create
        {"line", "L3 13 13 3;d3 13 1.6;d13 3 1.6"},
        {"midline", "L2 14 14 2;d8 8 1.8;D2 14 1.1;D14 2 1.1"},
        {"rect2", "R3 4 13 12;d3 4 1.5;d13 12 1.5"},
        {"rect3", "Q2 9 8 3 14 9 8 15;d2 9 1.4;d8 3 1.4;d14 9 1.4"},
        {"rectc", "R2 4 14 12;d8 8 1.5;D14 12 1"},
        {"ellipse", "E8 8 6.5 4;d8 8 1.2;l8 8 14.5 8"},
        {"arc3", "a8 11 6 0 180;D2 11 1.2;D14 11 1.2;D8 5 1.2"},
        {"arcc", "a8 11 6 20 160;D8 11 1.3;K8 11 13.6 9"},
        {"arct", "L1 13 7 13;a7 8 5 -90 90"},
        {"circle", "C8 8 6;l2 8 14 8;D8 8 1.2"},
        {"circle2", "c8 8 6;D2 8 1.4;D14 8 1.4"},
        {"circle3", "c8 8 6;D2 8 1.3;D12.2 3.6 1.3;D10 13.7 1.3"},
        {"circlet2", "L1 2 15 2;L1 14 15 14;c8 8 6"},
        {"circlet3", "Q1 14 15 14 8 1.5;c8 10 3.4"},
        {"polyc", "L8 8 13.6 8;x8 8 5.6 1.1547;D8 8 1.4;D13.6 8 1.4"},
        {"polyi", "L8 8 8 1.5;x8 8 6.5 1;D8 8 1.4;D8 1.5 1.4"},
        {"polye", "Q8 2 13.7 6.2 11.5 13 4.5 13 2.3 6.2;l4.5 13 11.5 13"},
        {"slotcc", SLOT ";d4 8 1.3;d12 8 1.3;K4 8 12 8"},
        {"sloto", SLOT ";l0 8 16 8"},
        {"slotcp", SLOT ";d8 8 1.4;D12 8 1"},
        {"splinefit", "S2 12 6 4 10 12 14 4;d2 12 1.2;d6 4 1.2;d10 12 1.2;d14 4 1.2"},
        {"splinectrl", "K2 13 5 3 11 13 14 3;s2 13 5 6.5 8 8 11 9.5 14 3"},
        {"conic", "K2 14 8 2 14 14;s2 14 5 7.5 8 6 11 7.5 14 14"},
        {"point", "L8 3 8 13;L3 8 13 8;d8 8 2"},
        {"mirror", "K8 1 8 15;Q2 4 6 12 2 12;q14 4 10 12 14 12"},
        {"cpattern", "D8 8 1;C8 3 1.6;c13 8 1.6;c8 13 1.6;C3 8 1.6"},
        {"rpattern", "R2 2 6 6;r10 2 14 6;r2 10 6 14;r10 10 14 14"},
        {"dim", "L2 4 2 12;L14 4 14 12;l4.6 8 11.4 8;h2 8 -1 -0;h14 8 1 0"},
        // ---- sketch modify
        {"skfillet", "L3 14 3 8;L8 3 14 3;a8 8 5 90 180"},
        {"skchamfer", "L3 14 3 8;L8 3 14 3;l3 8 8 3"},
        {"blend", "L1 12 6 12;L10 4 15 4;s6 12 8.5 10 10 4"},
        {"offset", "S2 14 7 9 14 8;s2 10 6 5 14 4"},
        {"trim", "L2 8 8 8;K8 8 14 8;L8 2 8 14;d8 8 1.2"},
        {"extend", "L2 10 9 10;k9 10 13 10;L13 3 13 14"},
        {"break", "L2 8 7 8;L9 8 14 8;d7 8 1.2;d9 8 1.2"},
        {"skscale", "R2 8 8 14;r2 2 14 14;l8 8 13 3"},
        {"move", "l8 4 8 12;l4 8 12 8;h8 0.8 0 -1;h8 15.2 0 1;h0.8 8 -1 0;h15.2 8 1 0"},
        {"rotate", "w8 8 5.8 -52 -355;D8 8 1.3"},
        {"canvas", "R2 3 14 13;L2 11 6 7 9 10 11 8 14 11;d11 6 1.3"},
        {"dxf", "Q3 2 10 2 13 5 13 14 3 14;l5 8 11 8;l5 11 9 11"},
        {"project", CUBE ";k8 14 8 16"},
        {"finish", "l3 8 7 12 13 4"},
        {"construction", "K2 14 14 2"},
        // ---- solid create
        {"sketch", PLANE ";l7 10 13 4;l12 3 14 5"},
        {"form", "c8 8 6;E8 8 6 2.2"},
        {"extrude", "g1 11 8 14 15 11 8 8;" PLANE ";l8 11 8 4;h8 1.4 0 -1"},
        {"revolve", "K2 1 2 15;R4 5 8 11;a2 8 10 -50 50"},
        {"sweep", "S2 13 6 12 9 6 14 3;r1 10 4 14"},
        {"loft", "E8 13 5 1.5;e8 3 3 1;L3 13 5 3;L13 13 11 3"},
        {"rib", "g2 6 2 14 10 14;L2 2 2 14 14 14"},
        {"thread", "L4 2 4 14;L12 2 12 14;l4 4 12 2;l4 8 12 6;l4 12 12 10"},
        {"box", CUBE ";q2 5 8 2 14 5 8 8"},
        {"cylinder", "e8 4 6 2;L2 4 2 12;L14 4 14 12;B8 12 6 2 180 360"},
        {"sphere", "C8 8 6;b8 8 6 2 180 360"},
        {"coil", "S3 3 13 5 3 7 13 9 3 11 13 13"},
        {"pipe", "S2 13 7 7 14 3;c2.5 12.5 2"},
        {"somirror", "K8 1 8 15;Q2 4 6 4 6 12 2 12;q10 4 14 4 14 12 10 12"},
        {"thicken", "S2 7 8 5 14 7;s2 11 8 9 14 11;L2 7 2 11;L14 7 14 11"},
        {"boundaryfill", "g8 8 14 8 14 14 8 14;R2 2 14 14;L2 8 14 8;L8 2 8 14"},
        // ---- solid modify
        {"presspull", "g2 10 8 13 14 10 8 7;Q2 10 8 13 14 10 8 7;l8 9 8 3.6;h8 1 0 -1"},
        {"fillet", "L3 8 3 14 14 14 14 3 8 3;a8 8 5 90 180"},
        {"chamfer", "L3 7 3 14 14 14 14 3 9 3;l3 7 9 3"},
        {"shell", "L2 4 2 14 14 14 14 4;l4.5 4 4.5 11.5 11.5 11.5 11.5 4"},
        {"draft", "L6 3 4 14 12 14 10 3;l6 3 10 3;K12 14 12 3"},
        {"scale", "R2 8 8 14;r2 2 14 14;l8 8 11.16 4.84;h13 3 0.71 -0.71"},
        {"combine", "C6 8 4.2;c10 8 4.2"},
        {"offsetface", "Q2 11 8 14 14 11 8 8;q2 6 8 9 14 6 8 3"},
        {"splitface", "Q2 10 8 13 14 10 8 7;l5 8.5 11 11.5"},
        {"splitbody", CUBE ";l1 10 15 7"},
        {"align", "R3 4 7 11;R9 7 13 11;l1 13 15 13"},
        {"delete", "l3 3 13 13;l13 3 3 13"},
        {"remove", "Q4 5 12 5 11 14 5 14;L2 5 14 5;L6 2.5 10 2.5"},
        {"material", "C8 8 6;d6 6 1.6"},
        {"appearance", "C8 8 6;d5.5 6 1.2;d9 5 1.2;d11.5 8 1.2;D6 10.5 1.2"},
        {"materials", "R2 3 14 13;L2 6 14 6;d5 9.5 1.2;d8 9.5 1.2;D11 9.5 1.2"},
        {"bom", "R3 2 13 14;L5 5 11 5;L5 8 11 8;L5 11 9 11;d11.5 11 0.9"},
        // ---- construct
        {"ucs", "L3 13 9 8;L3 2 3 13;l3 13 14 13"},
        {"offsetplane", "Q1 12 7 15 15 12 9 9;q1 6 7 9 15 6 9 3"},
        {"angleplane", "Q1 12 7 15 15 12 9 9;q4 10 7 2 12 3 9 11"},
        {"tangentplane", "C6 9 4;q9 3 14 1 14 11 9 14"},
        {"midplane", "Q1 14 7 16 15 14 9 12;Q1 4 7 6 15 4 9 2;q1 9 7 11 15 9 9 7"},
        {"perpplane", "L1 12 15 12;q8 1 8 12 12 9 12 0"},
        {"plane2e", "g2 4 14 3 14 12 2 13;L2 4 2 13;L14 3 14 12"},
        {"plane3p", "q2 12 8 3 14 12;D2 12 1.4;D8 3 1.4;D14 12 1.4"},
        {"planepath", "S1 14 6 6 15 3;q7 4 11 6 11 12 7 10"},
        {"axiscyl", CYL ";l8 0 8 16"},
        {"axisperp", PLANE ";l8 11 8 1"},
        {"axis2pl", "Q1 10 6 14 15 10 10 6;Q3.5 12 3.5 5 12.5 1 12.5 8;l3.5 12 12.5 8"},
        {"axis2p", "l2 13 14 3;D2 13 1.4;D14 3 1.4"},
        {"axisedge", CUBE ";l14 0 14 16"},
        {"ptvertex", CUBE ";d8 8 2"},
        {"pt2e", "L2 2 14 14;L14 2 2 14;d8 8 2"},
        {"pt3pl", "Q1 9 8 12 15 9 8 6;L8 1 8 15;d8 9 1.8"},
        {"ptcenter", "C8 8 6;d8 8 2"},
        {"ptedgeplane", PLANE ";L4 2 12 15;d10 11.5 1.8"},
        {"ptpath", "S1 14 6 6 15 3;d7.5 7 1.8"},
        // ---- inspect
        {"measure", "R1 6 15 11;L4 6 4 8;L7 6 7 9;L10 6 10 8;l13 6 13 9"},
        {"section", "g1 9 15 7 15 10 1 12;" CUBE},
        {"asmotion", "L1 14 15 14;L4 14 8 4;w4 14 10 50 6;D4 14 1.6;D8 4 1.6"},
        {"asplay", "C8 8 6.5;q6 5 11 8 6 11"},
        {"ashome", "Q3 8 8 3 13 8 13 14 3 14;l8 14 8 9;d8 8 1.4"},
        {"makecheck", "Q1 2 5 2 5 10 15 10 15 14 1 14;l8 4.5 10.5 7 15 1.5"},
        {"interference", "g8 4.6 9.6 8 8 11.4 6.4 8;C6 8 4.5;C10 8 4.5"},
        {"com", "g8 8 14 8 8 14;g8 8 2 8 8 2;C8 8 6"},
        {"comb", "S2 12 6 7 10 8 14 12;l4 9.4 3 5.4;l6 7.6 6 3.6;l8 7.3 9 3.3;l10 8.2 11.5 4.4;l12 9.9 14.5 7"},
        {"curvmap", "f2 4 5 12;R5 4 8 12;R8 4 11 12;R11 4 14 12"},
        {"draftan", "g6 3 10 3 11 8 5 8;L6 3 3 14 13 14 10 3"},
        {"isocurve", "R2 2 14 14;L2 6 14 6;L2 10 14 10;l6 2 6 14;l10 2 10 14"},
        {"zebra", "F2 6 14 8;f2 2 14 4;f2 10 14 12"},
        {"selwindow", "K2 3 14 3 14 13 2 13 2 3;l10.84 10.84 13 13;h9 9 -0.71 -0.71"},
        {"selfree", "K3 4 10 2 14 7 11 13 5 12 2 8 3 4;l10.84 10.84 13 13;h9 9 -0.71 -0.71"},
        // ---- insert
        {"mcmaster", "R3 1.5 13 5;L6 5 6 14.5 10 14.5 10 5;l6 7.5 10 6.5;l6 10 10 9;l6 12.5 10 11.5"},
        {"library", "R1.5 2 4.5 14;R5.5 4 8.5 14;Q9.5 5 12 4.2 15 13.2 12.5 14;l1 15 15 15"},
        // ---- surface
        {"derive", "R2 2 9 9;r7 7 14 14;l9 5 12 5 12 7"},
        {"patch", "g2 4 14 3 13 13 3 12;Q2 4 14 3 13 13 3 12"},
        {"ruled", "L2 4 14 2;L2 13 14 11;l5 3.5 5 12.5;l8 3 8 12;l11 2.5 11 11.5"},
        {"soffset", "S2 12 8 8 14 12;s2 7 8 3 14 7"},
        {"spattern", "Q2 3 6 3 6 7 2 7;q10 3 14 3 14 7 10 7;q2 10 6 10 6 14 2 14;q10 10 14 10 14 14 10 14"},
        {"strim", "g8 4 14 4 14 13 8 13;Q2 4 14 4 14 13 2 13;K8 4 8 13"},
        {"untrim", "Q2 4 14 4 14 13 2 13;c8 8.5 2.5"},
        {"sextend", "Q2 4 10 4 10 13 2 13;k10 4 14 4 14 13 10 13"},
        {"stitch", "Q1 4 7 4 7 12 1 12;Q9 4 15 4 15 12 9 12;l7 6 9 6;l7 8 9 8;l7 10 9 10"},
        {"unstitch", "Q1 4 6 4 6 12 1 12;Q10 4 15 4 15 12 10 12;k8 3 8 13"},
        {"reverse", "Q2 10 8 13 14 10 8 7;l8 10 8 5.6;h8 3 0 -1;L8 10 8 15"},
        // ---- form
        {"fbox", CUBE DOTS},
        {"fplane", "Q1 10 8 6 15 10 8 14;L4.5 8 11.5 12;L4.5 12 11.5 8;d8 10 1;d1 10 0.9;d8 6 0.9;d15 10 0.9;d8 14 0.9"},
        {"fcyl", CYL ";d2 4 1;d14 4 1;d2 12 1;d14 12 1;d8 6 1;d8 14 1"},
        {"fsphere", "C8 8 6;B8 8 6 2 180 360;d2 8 1;d14 8 1;d8 2 1;d8 14 1;d8 10 1"},
        {"fpipe", "S2 13 7 7 14 3;C2.5 12.5 2;d7 7 1;d14 3 1;d2.5 12.5 1"},
        {"fface", "Q2 3 13 2 14 13 3 13;d2 3 1.3;d13 2 1.3;d14 13 1.3;d3 13 1.3"},
        {"fedit", "C6 10 4;l14 10 6 10 6 2;l6 10 1.5 14.5;d6 10 1.2"},
        {"fpencil", "Q4.2 10.2 11.5 2.9 13.1 4.5 5.8 11.8;L4.2 10.2 2.5 13.5 5.8 11.8;l10.1 4.3 11.7 5.9;k1 15.2 9 15.2"},
        {"feditcurve", "S2 12 6 6 10 10 14 6;d6 6 1.4;d10 10 1.4"},
        {"finsertedge", "R2 2 14 14;L8 2 8 14;k2 8 14 8"},
        {"fsubdivide", "R2 2 14 14;l8 2 8 14;l2 8 14 8"},
        {"finsertpoint", "R2 2 14 14;l2 9 14 9;d8 9 1.6"},
        {"fmergeedge", "R1 3 7 13;R9 3 15 13;l7 8 9 8"},
        {"fbridge", "g5 3 11 3 11 13 5 13;R1 3 5 13;R11 3 15 13"},
        {"ffillhole", "g5 6 11 6 11 11 5 11;Q2 4 14 4 14 13 2 13"},
        {"fweld", "D5 8 1.6;D11 8 1.6;l6.5 8 9.5 8"},
        {"funweld", "D4 8 1.6;D12 8 1.6;k6 8 10 8"},
        {"fcrease", "L2 13 8 4 14 13;l8 4 8 13"},
        {"funcrease", "A8 13 6 0 180;k8 7 8 13"},
        {"fbevel", "L2 13 6 3;L10 3 14 13;l6 3 10 3"},
        {"fslide", "L2 8 14 8;l5 5 8.4 5;h11 5 1 0"},
        {"fmirrori", "K8 1 8 15;C4 8 3;c12 8 3"},
        {"fcirci", "C8 8 6;K8 2 8 14;K2 8 14 8;d8 8 1"},
        {"fmirrord", "K8 1 8 15;R2 5 6 11;r10 5 14 11"},
        {"fcircd", "C8 3 2;c13 8 2;C8 13 2;c3 8 2"},
        {"fclearsym", "K8 1 8 15;l3 3 13 13;l13 3 3 13"},
        {"fconvert", "C4.5 8 3.5;l8 8 12.4 8;h15.2 8 1 0"},
        // ---- app chrome
        {"doc", "Q4 2 10 2 13 5 13 14 4 14 4 2;L10 2 10 5 13 5"},
        {"open", "L1.3 13.4 1.3 3.2 5.8 3.2 7.4 5.1 13.1 5.1 13.1 7.5;q1.3 13.4 4 7.5 15.7 7.5 13 13.4"},
        {"save", "l4.5 14 4.5 9 11.5 9 11.5 14;M4.8 2 10 5.8;Q2 2 11.5 2 14 4.5 14 14 2 14"},
        {"undo", "W8.3 9 5.4 -47 168"},
        {"redo", "W7.7 9 5.4 227 12"},
        {"gear", "*"},
        {"home", "Q3.2 7.4 3.2 14.4 12.8 14.4 12.8 7.4;L0.6 9 8 2 15.4 9"},
        {"rec", "d8 8 4.5"},
        {"min", "L4 8 12 8"},
        {"max", "R4 4 12 12"},
        {"restore", "R3 6 10 13;L6 6 6 3 13 3 13 10 10 10"},
        {"close", "L4 4 12 12;L12 4 4 12"},
        {"eye", "Y;D8 8 1.8"},
        {"eyeoff", "Y;L2.5 13.5 13.5 2.5"},
        {"body", CUBE},
        {"skitem", PLANE ";l4 10.5 8 8.5 12 11"},
        {"plane", PLANE},
        {"axis", "L2 14 14 2"},
        {"pt", "D8 8 2.2"},
        {"origin", "L3 13 9 8;L3 2 3 13;l3 13 14 13"},
        {"branch", "L5 2 5 14;S5 10 9 8 11 4;D5 14 1.4;d11 4 1.4;D5 2 1.4"},
        {"warn", "!"},
        {"terminal", "R1 2 15 14;l4 6 7 8 4 10;L8 11 12 11"},
        {"copy", "R5 5 14 14;L2 11 2 2 11 2"},
        {"chev", "L4 6 8 10 12 6"},
        {"plus", "L8 3 8 13;L3 8 13 8"},
        {"python", "R1 2 15 14;l4 6 7 8 4 10;l8 11 12 11"},
        {"claude", "d8 8 2;L8 2 8 5;L8 11 8 14;L2 8 5 8;L11 8 14 8;L3.8 3.8 5.9 5.9;L10.1 10.1 12.2 12.2;L12.2 3.8 10.1 5.9;L3.8 12.2 5.9 10.1"},
        {"loop", "w8 8 5.8 -52 -355"},
        {"component", "Q4 3 8 5 8 10 4 12 0 10 0 5;L0 5 4 7 8 5;L4 7 4 12;q12 5 16 7 16 12 12 14 8 12 8 7;l8 7 12 9 16 7;l12 9 12 14"},
        {"assembly", "Q8 1 12 3 12 7 8 9 4 7 4 3;L4 3 8 5 12 3;L8 5 8 9;q4 7 8 9 8 13 4 15 0 13 0 9;l0 9 4 11 8 9;l4 11 4 15;q12 7 16 9 16 13 12 15 8 13 8 9;l8 9 12 11 16 9;l12 11 12 15"},
        {"folder", "L1.3 13.4 1.3 3.2 5.8 3.2 7.4 5.1 13.1 5.1 13.1 7.5;q1.3 13.4 4 7.5 15.7 7.5 13 13.4"},
        {"fit", "L1.5 5 1.5 1.5 5 1.5;L11 1.5 14.5 1.5 14.5 5;L14.5 11 14.5 14.5 11 14.5;L5 14.5 1.5 14.5 1.5 11;r5.3 5.3 10.7 10.7"},
        {"persp", "Q4 4 12 4 15 13 1 13"},
        {"grid", "#3"},
        {"zoomwin", "C6.5 6.5 4.5;L9.8 9.8 14.5 14.5;r4.5 4.5 8.5 8.5"},
    };
    return m;
}


namespace {
struct Cmd { char op; bool accent; std::vector<float> v; bool cap0 = false, cap1 = false; };
// scripts are read once; open line ends that meet another line get a square end, so the corner is closed
const std::vector<Cmd>& parsed(const char* src) {
    static std::map<const char*, std::vector<Cmd>> cache;
    auto it = cache.find(src);
    if (it != cache.end()) return it->second;
    std::vector<Cmd> out;
    std::stringstream ss(src);
    std::string cmd;
    while (std::getline(ss, cmd, ';')) {
        if (cmd.empty()) continue;
        Cmd c; c.accent = cmd[0] >= 'a' && cmd[0] <= 'z'; c.op = (char)toupper(cmd[0]);
        std::istringstream ns(cmd.substr(1));
        float f; while (ns >> f) c.v.push_back(f);
        out.push_back(c);
    }
    auto meets = [&](const Cmd* me, float x, float y) {
        for (auto& o : out) if (&o != me && o.op == 'L' && o.v.size() >= 4)
            if ((o.v[0] == x && o.v[1] == y) || (o.v[o.v.size() - 2] == x && o.v.back() == y)) return true;
        return false;
    };
    for (auto& c : out) if (c.op == 'L' && c.v.size() >= 4) { c.cap0 = meets(&c, c.v[0], c.v[1]); c.cap1 = meets(&c, c.v[c.v.size() - 2], c.v.back()); }
    return cache[src] = out;
}
}

void drawIcon(ImDrawList* dl, const std::string& key, ImVec2 pos, float size, ImU32 base, ImU32 accent) {
    auto it = icons().find(key);
    const char* src = it == icons().end() ? "R3 3 13 13;l3 3 13 13" : it->second;
    pos = ImVec2(std::round(pos.x), std::round(pos.y));
    const float s = size / 16.f, rad = 3.14159265f / 180.f;
    const float th = std::max(1.f, std::round(std::round(size * 0.07f) * 0.72f));   // whole pixels: crisp at every size
    const bool odd = ((int)th & 1) != 0;
    auto snap = [&](float v) { return odd ? std::floor(v) + 0.5f : std::round(v); };
    auto P = [&](float x, float y) { return ImVec2(snap(pos.x + x * s), snap(pos.y + y * s)); };
    auto tri = [&](ImVec2 a, ImVec2 b, ImVec2 d, ImU32 c) {   // smooth edges need a clockwise triangle
        if ((b.x - a.x) * (d.y - a.y) - (b.y - a.y) * (d.x - a.x) < 0) std::swap(b, d);
        dl->AddTriangleFilled(a, b, d, c);
    };
    const float hl = 3.8f * s, hw = 2.f * s;   // arrow head: length and half width
    auto head = [&](ImVec2 tip, float dx, float dy, ImU32 c) {
        ImVec2 b(tip.x - dx * hl, tip.y - dy * hl);
        tri(tip, ImVec2(b.x - dy * hw, b.y + dx * hw), ImVec2(b.x + dy * hw, b.y - dx * hw), c);
    };
    for (const Cmd& cmd : parsed(src)) {
        const std::vector<float>& v = cmd.v;
        const ImU32 col = cmd.accent ? accent : base;
        const ImU32 fill = (col & 0x00FFFFFF) | ((ImU32)(((col >> 24) & 0xFF) * 0.35f) << 24);
        std::vector<ImVec2> pts;
        switch (cmd.op) {
        case 'L': {
            for (size_t i = 1; i < v.size(); i += 2) pts.push_back(P(v[i - 1], v[i]));
            if (pts.size() < 2) break;
            auto cap = [&](ImVec2& e, ImVec2 n) { float dx = e.x - n.x, dy = e.y - n.y, l = std::hypot(dx, dy); if (l > 0) { e.x += dx / l * th * 0.5f; e.y += dy / l * th * 0.5f; } };
            if (cmd.cap0) cap(pts[0], pts[1]);
            if (cmd.cap1) cap(pts.back(), pts[pts.size() - 2]);
            dl->AddPolyline(pts.data(), (int)pts.size(), col, 0, th);
        } break;
        case 'K': for (size_t i = 3; i < v.size(); i += 2) {   // starts and ends with a dash
                ImVec2 a = P(v[i - 3], v[i - 2]), b = P(v[i - 1], v[i]);
                float L = std::hypot(b.x - a.x, b.y - a.y); int n = std::max(1, (int)std::round(L / std::max(2.f, 2.2f * s))) | 1;
                for (int k = 0; k < n; k += 2) { float t0 = (float)k / n, t1 = (float)(k + 1) / n;
                    ImVec2 d[2] = {ImVec2(a.x + (b.x - a.x) * t0, a.y + (b.y - a.y) * t0), ImVec2(a.x + (b.x - a.x) * t1, a.y + (b.y - a.y) * t1)};
                    dl->AddPolyline(d, 2, col, 0, th); }
            } break;
        case 'Q': case 'G': {
            for (size_t i = 1; i < v.size(); i += 2) pts.push_back(P(v[i - 1], v[i]));
            if (pts.size() < 2) break;
            if (cmd.op == 'G') dl->AddConvexPolyFilled(pts.data(), (int)pts.size(), fill);
            else dl->AddPolyline(pts.data(), (int)pts.size(), col, ImDrawFlags_Closed, th);
        } break;
        case 'R': if (v.size() >= 4) { ImVec2 a = P(v[0], v[1]), b = P(v[2], v[3]); ImVec2 q[4] = {a, ImVec2(b.x, a.y), b, ImVec2(a.x, b.y)}; dl->AddPolyline(q, 4, col, ImDrawFlags_Closed, th); } break;
        case 'F': if (v.size() >= 4) dl->AddRectFilled(P(v[0], v[1]), P(v[2], v[3]), cmd.accent ? col : fill); break;
        case 'M': if (v.size() >= 4) dl->AddRectFilled(P(v[0], v[1]), P(v[2], v[3]), col); break;
        case 'D': if (v.size() >= 3) dl->AddCircleFilled(P(v[0], v[1]), std::max(1.1f, v[2] * s), col, 20); break;
        case 'H': if (v.size() >= 4) head(P(v[0], v[1]), v[2], v[3], col); break;
        case 'W': if (v.size() >= 5) {   // the head lies along the chord of its part of the arc
            float a0 = -v[3] * rad, a1 = -v[4] * rad, sg = a1 > a0 ? 1.f : -1.f, r = v[2] * s, mid = a1 - sg * hl * 0.5f / r;
            ImVec2 c(pos.x + v[0] * s, pos.y + v[1] * s);
            dl->PathArcTo(c, r, a0, a1 - sg * (hl / r - 0.12f), 32);
            dl->PathStroke(col, 0, th);
            head(ImVec2(c.x + r * std::cos(a1), c.y + r * std::sin(a1)), -std::sin(mid) * sg, std::cos(mid) * sg, col);
        } break;
        case 'O': case 'X': if (v.size() >= 3) {   // the same centre and radius as a circle C
            ImVec2 lo = P(v[0] - v[2], v[1] - v[2]), hi = P(v[0] + v[2], v[1] + v[2]), c((lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f);
            const float r = (hi.x - lo.x) * 0.5f;
            if (cmd.op == 'O') { dl->AddCircleFilled(c, r, fill, 48); break; }
            for (int i = 0; i < 6; ++i) { float a = i * 60 * rad; pts.push_back(ImVec2(c.x + r * v[3] * std::sin(a), c.y - r * v[3] * std::cos(a))); }
            dl->AddPolyline(pts.data(), 6, col, ImDrawFlags_Closed, th);
        } break;
        case '*': {   // eight wide teeth on a ring
            const ImVec2 c(pos.x + size * 0.5f, pos.y + size * 0.5f);
            for (int i = 0; i < 8; ++i) {
                float a = i * 45 * rad, ca = std::cos(a), sa = std::sin(a);
                ImVec2 q[2] = {ImVec2(c.x + ca * 0.28f * size, c.y + sa * 0.28f * size), ImVec2(c.x + ca * 0.46f * size, c.y + sa * 0.46f * size)};
                dl->AddPolyline(q, 2, base, 0, th * 1.8f);
            }
            dl->AddCircle(c, 0.29f * size, base, 48, th);
            dl->AddCircleFilled(c, 0.1f * size, accent, 32);
        } break;
        case '#': if (!v.empty()) {
            const int n = std::max(1, (int)v[0]);
            const float cell = std::max(2.f, std::round(12 * s / n)), e = cell * n, x0 = snap(pos.x + (size - e) * 0.5f), y0 = snap(pos.y + (size - e) * 0.5f);
            for (int i = 1; i < n; ++i) {
                ImVec2 a[2] = {ImVec2(x0 + i * cell, y0), ImVec2(x0 + i * cell, y0 + e)}, b[2] = {ImVec2(x0, y0 + i * cell), ImVec2(x0 + e, y0 + i * cell)};
                dl->AddPolyline(a, 2, col, 0, th); dl->AddPolyline(b, 2, col, 0, th);
            }
            ImVec2 q[4] = {ImVec2(x0, y0), ImVec2(x0 + e, y0), ImVec2(x0 + e, y0 + e), ImVec2(x0, y0 + e)};
            dl->AddPolyline(q, 4, col, ImDrawFlags_Closed, th);
        } break;
        case 'Y': {   // two arcs in one closed path: pointed, joined corners
            const float r = 8.6f * s, a = 0.876f;
            ImVec2 c(pos.x + 8 * s, pos.y + 8 * s);
            dl->PathArcTo(ImVec2(c.x, c.y + r * std::cos(a)), r, -1.5708f - a, -1.5708f + a, 24);
            dl->PathArcTo(ImVec2(c.x, c.y - r * std::cos(a)), r, 1.5708f - a + 0.02f, 1.5708f + a - 0.02f, 24);
            dl->PathStroke(col, ImDrawFlags_Closed, th);
        } break;
        case '!': {   // everything measured from one centre line
            const float cx = snap(pos.x + 8 * s), w = std::round(7 * s), y0 = snap(pos.y + 1.6f * s), y1 = snap(pos.y + 14 * s);
            ImVec2 q[3] = {{cx, y0}, {cx + w, y1}, {cx - w, y1}};
            dl->AddPolyline(q, 3, col, ImDrawFlags_Closed, th);
            const float x = cx - th * 0.5f, foot = std::round(y1 - th * 0.5f - 1.6f * s), dot = foot - th;
            dl->AddRectFilled(ImVec2(x, dot), ImVec2(x + th, foot), col);
            dl->AddRectFilled(ImVec2(x, std::round(pos.y + 6.7f * s)), ImVec2(x + th, dot - std::max(1.f, std::round(0.8f * s))), col);
        } break;
        case 'C': case 'E': case 'B': case 'A': {
            float cx, cy, rx, ry, a0 = 0, a1 = 360;
            if (v.size() < 3) break;
            cx = v[0]; cy = v[1]; rx = ry = v[2];
            if (cmd.op == 'A') { if (v.size() < 5) break; a0 = v[3]; a1 = v[4]; }
            else if (cmd.op != 'C') { if (v.size() < 4) break; ry = v[3]; if (cmd.op == 'B') { if (v.size() < 6) break; a0 = v[4]; a1 = v[5]; } }
            // the four extremes sit on whole pixels, like the lines that end there
            ImVec2 lo = P(cx - rx, cy - ry), hi = P(cx + rx, cy + ry), c((lo.x + hi.x) * 0.5f, (lo.y + hi.y) * 0.5f);
            float Rx = (hi.x - lo.x) * 0.5f, Ry = (hi.y - lo.y) * 0.5f;
            const bool closed = a1 - a0 >= 360;
            int n = std::max(8, (int)(std::fabs(a1 - a0) / 8));
            for (int i = 0; i < n + (closed ? 0 : 1); i++) { float a = (a0 + (a1 - a0) * i / n) * rad; pts.push_back(ImVec2(c.x + Rx * std::cos(a), c.y - Ry * std::sin(a))); }
            dl->AddPolyline(pts.data(), (int)pts.size(), col, closed ? ImDrawFlags_Closed : 0, th);
        } break;
        case 'S': {
            std::vector<ImVec2> cp; for (size_t i = 1; i < v.size(); i += 2) cp.push_back(P(v[i - 1], v[i]));
            if (cp.size() < 2) break;
            for (size_t i = 0; i + 1 < cp.size(); i++) {
                ImVec2 p0 = i ? cp[i - 1] : cp[i], p1 = cp[i], p2 = cp[i + 1], p3 = i + 2 < cp.size() ? cp[i + 2] : cp[i + 1];
                for (int k = 0; k < 8; k++) {
                    float t = k / 8.f, t2 = t * t, t3 = t2 * t;
                    pts.push_back(ImVec2(0.5f * (2 * p1.x + (-p0.x + p2.x) * t + (2 * p0.x - 5 * p1.x + 4 * p2.x - p3.x) * t2 + (-p0.x + 3 * p1.x - 3 * p2.x + p3.x) * t3),
                                         0.5f * (2 * p1.y + (-p0.y + p2.y) * t + (2 * p0.y - 5 * p1.y + 4 * p2.y - p3.y) * t2 + (-p0.y + 3 * p1.y - 3 * p2.y + p3.y) * t3)));
                }
            }
            pts.push_back(cp.back());
            dl->AddPolyline(pts.data(), (int)pts.size(), col, 0, th);
        } break;
        default: break;
        }
    }
}

bool iconButton(const char* id, const std::string& icon, float size, bool active, const char* tip, bool enabled) {
    ImGui::PushID(id);
    ImVec2 p = ImGui::GetCursorScreenPos();
    float pad = std::max(3.f, size * 0.16f);
    ImVec2 sz(size + pad * 2, size + pad * 2);
    bool pressed = ImGui::InvisibleButton("##ib", sz) && enabled;
    uiMark(std::string("btn:") + id);
    bool hov = ImGui::IsItemHovered();
    ImDrawList* dl = ImGui::GetWindowDrawList();
    if (active) dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), col("accent", 0.22f));
    else if (hov && enabled) dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), col("buttonHover"));
    ImU32 base = enabled ? col("text") : col("textDim", 0.6f);
    drawIcon(dl, icon, ImVec2(p.x + pad, p.y + pad), size, base, enabled ? col("accent") : base);
    if (tip && hov) ImGui::SetTooltip("%s", tip);
    ImGui::PopID();
    return pressed;
}

} // namespace ui
} // namespace c4d

namespace c4d { namespace ui {
static std::map<std::string, std::array<float, 4>> s_rectsCur, s_rectsPrev;
void uiMark(const std::string& name) { ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(); s_rectsCur[name] = {a.x, a.y, b.x, b.y}; }
void uiMarkRect(const std::string& name, ImVec2 a, ImVec2 b) { s_rectsCur[name] = {a.x, a.y, b.x, b.y}; }
void uiRectsNewFrame() { s_rectsPrev.swap(s_rectsCur); s_rectsCur.clear(); }
const std::map<std::string, std::array<float, 4>>& uiRects() { return s_rectsPrev; }
} }
