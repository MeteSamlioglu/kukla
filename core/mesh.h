#pragma once

#include <vector>

#include "skeleton.h"

namespace kukla {

// Editing meshes. Points are in image space: pixels from the image's center, Y up.

// Triangles that connect the points with as few slivers as possible, over their whole hull.
std::vector<std::array<int, 3>> triangulate(const std::vector<Vec2>& points);

// Adds a point inside the mesh, or on its edge when it lies closer to that than `snap`, and
// returns its index: always the last one. The mesh keeps its shape; weights are blended. `mix`
// says what the new point is made of, so that deform keys can be extended too. Returns -1
// outside the mesh or on top of another point.
int insertPoint(Mesh& mesh, Vec2 point, double snap, std::vector<Influence>& mix);

// Takes a point out and closes the hole. Later points move down by one index. Returns false
// and changes nothing when too little would be left.
bool removePoint(Mesh& mesh, int index);

// True when moving the point there keeps every triangle the right way round.
bool canMovePoint(const Mesh& mesh, int index, Vec2 to);

// A mesh around the opaque part of a picture: its outline with some room to spare, and points
// inside. `alpha` has one value from 0 to 1 per pixel, top row first. `spacing` is the wished
// distance between points, in units of the attachment. Empty if there is nothing to see.
Mesh traceMesh(const std::vector<float>& alpha, int width, int height, double unitWidth, double unitHeight, double spacing);

}  // namespace kukla
