#pragma once
// Volume and area of a shape. The quick form of BRepGProp takes a fixed number of points per edge: a long spline edge with hundreds of
// segments (a wing profile, a scanned outline) then comes out up to 25 % wrong. The form with a tolerance divides until the value holds.
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
namespace measure {
inline void volume(const TopoDS_Shape& s, GProp_GProps& g) { BRepGProp::VolumeProperties(s, g, 1e-4); }
inline void surface(const TopoDS_Shape& s, GProp_GProps& g) { BRepGProp::SurfaceProperties(s, g, 1e-4); }
// For the steps of a design: a sketch origin at the centre of a face, the face or profile a step refers to. The quick form on purpose:
// a design must replay to the same place as in the version that saved it, and the same shape must give the same number.
inline void placeSurface(const TopoDS_Shape& s, GProp_GProps& g) { BRepGProp::SurfaceProperties(s, g); }
}
