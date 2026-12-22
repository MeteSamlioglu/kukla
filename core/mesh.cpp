#include "mesh.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <set>

namespace kukla {
namespace {

double cross(Vec2 a, Vec2 b, Vec2 c) { return (b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x); }
double distance(Vec2 a, Vec2 b) { return std::hypot(a.x - b.x, a.y - b.y); }

Vec2 closestOn(Vec2 a, Vec2 b, Vec2 p, double& t) {
    const double dx = b.x - a.x, dy = b.y - a.y, length2 = dx * dx + dy * dy;
    t = length2 > 0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length2, 0.0, 1.0) : 0;
    return {a.x + dx * t, a.y + dy * t};
}

// Whether d lies inside the circle through a, b and c, which run counterclockwise.
bool inCircle(Vec2 a, Vec2 b, Vec2 c, Vec2 d) {
    const double ax = a.x - d.x, ay = a.y - d.y, bx = b.x - d.x, by = b.y - d.y, cx = c.x - d.x, cy = c.y - d.y;
    const double aa = ax * ax + ay * ay, bb = bx * bx + by * by, cc = cx * cx + cy * cy;
    const double det = aa * (bx * cy - by * cx) - bb * (ax * cy - ay * cx) + cc * (ax * by - ay * bx);
    return det > 1e-9 * (aa + bb + cc);
}

// Turns the shared edges around a new point until no neighbour lies in a triangle's circle.
void improve(Mesh& mesh, int point) {
    const auto& p = mesh.points;
    for (int round = 0; round < 200; ++round) {
        bool changed = false;
        for (auto& t : mesh.triangles) {
            const auto at = std::find(t.begin(), t.end(), point);
            if (at == t.end()) continue;
            const int k = static_cast<int>(at - t.begin()), b = t[(k + 1) % 3], c = t[(k + 2) % 3];
            for (auto& u : mesh.triangles) {
                if (&u == &t) continue;
                int d = -1;
                for (int i = 0; i < 3; ++i)
                    if (u[i] == c && u[(i + 1) % 3] == b) d = u[(i + 2) % 3];
                if (d < 0 || d == point || !inCircle(p[point], p[b], p[c], p[d])) continue;
                if (cross(p[point], p[b], p[d]) <= 1e-9 || cross(p[point], p[d], p[c]) <= 1e-9) continue;
                t = {point, b, d};
                u = {point, d, c};
                changed = true;
                break;
            }
            if (changed) break;
        }
        if (!changed) return;
    }
}

void orient(Mesh& mesh) {
    for (auto& t : mesh.triangles)
        if (cross(mesh.points[t[0]], mesh.points[t[1]], mesh.points[t[2]]) < 0) std::swap(t[1], t[2]);
}

bool inside(const std::vector<Vec2>& polygon, Vec2 p) {
    bool in = false;
    for (size_t i = 0, j = polygon.size() - 1; i < polygon.size(); j = i++) {
        const Vec2 a = polygon[i], b = polygon[j];
        if ((a.y > p.y) != (b.y > p.y) && p.x < (b.x - a.x) * (p.y - a.y) / (b.y - a.y) + a.x) in = !in;
    }
    return in;
}

// Keeps the points a straight line would miss by more than the tolerance.
void simplify(const std::vector<Vec2>& line, size_t a, size_t b, double tolerance, std::vector<bool>& keep) {
    double worst = tolerance;
    size_t at = 0;
    for (size_t i = a + 1; i < b; ++i) {
        double t = 0;
        const double d = distance(line[i], closestOn(line[a], line[b], line[i], t));
        if (d > worst) worst = d, at = i;
    }
    if (!at) return;
    keep[at] = true;
    simplify(line, a, at, tolerance, keep);
    simplify(line, at, b, tolerance, keep);
}

}  // namespace

std::vector<std::array<int, 3>> triangulate(const std::vector<Vec2>& input) {
    // Bowyer-Watson: points are added one by one to a triangle that holds them all.
    const int count = static_cast<int>(input.size());
    if (count < 3) return {};
    Vec2 low = input[0], high = input[0];
    for (const Vec2 p : input) low = {std::min(low.x, p.x), std::min(low.y, p.y)}, high = {std::max(high.x, p.x), std::max(high.y, p.y)};
    const double size = std::max({high.x - low.x, high.y - low.y, 1e-6});
    const Vec2 middle{(low.x + high.x) / 2, (low.y + high.y) / 2};
    std::vector<Vec2> p = input;
    // Points on a regular grid share circles; a tiny shake makes every case an ordinary one.
    for (int i = 0; i < count; ++i) p[i].x += size * 1e-7 * ((i * 7919) % 101 - 50) / 50.0, p[i].y += size * 1e-7 * ((i * 104729) % 97 - 48) / 48.0;
    p.push_back({middle.x - 40 * size, middle.y - 30 * size});
    p.push_back({middle.x + 40 * size, middle.y - 30 * size});
    p.push_back({middle.x, middle.y + 50 * size});
    std::vector<std::array<int, 3>> triangles{{count, count + 1, count + 2}};
    for (int i = 0; i < count; ++i) {
        std::set<std::pair<int, int>> edges;
        std::vector<std::array<int, 3>> kept;
        for (const auto& t : triangles) {
            if (!inCircle(p[t[0]], p[t[1]], p[t[2]], p[i])) {
                kept.push_back(t);
                continue;
            }
            for (int k = 0; k < 3; ++k) {
                const std::pair edge{t[k], t[(k + 1) % 3]};
                if (!edges.erase({edge.second, edge.first})) edges.insert(edge);
            }
        }
        for (const auto& [a, b] : edges) kept.push_back({a, b, i});
        triangles = std::move(kept);
    }
    std::erase_if(triangles, [&](const std::array<int, 3>& t) {
        return std::max({t[0], t[1], t[2]}) >= count || cross(input[t[0]], input[t[1]], input[t[2]]) <= size * size * 1e-9;
    });
    return triangles;
}

int insertPoint(Mesh& mesh, Vec2 point, double snap, std::vector<Influence>& mix) {
    for (const Vec2 p : mesh.points)
        if (distance(p, point) < 1e-3) return -1;
    Mesh next = mesh;
    orient(next);
    const int index = static_cast<int>(next.points.size());
    mix.clear();

    // The nearest edge first: a point on an edge splits the triangles on both sides.
    double nearest = snap, along = 0;
    std::pair<int, int> edge{-1, -1};
    Vec2 onEdge{};
    std::map<std::pair<int, int>, int> uses;
    for (const auto& t : next.triangles)
        for (int k = 0; k < 3; ++k) ++uses[std::minmax(t[k], t[(k + 1) % 3])];
    int holder = -1;
    for (size_t i = 0; i < next.triangles.size(); ++i) {
        const auto& t = next.triangles[i];
        if (cross(next.points[t[0]], next.points[t[1]], point) >= 0 && cross(next.points[t[1]], next.points[t[2]], point) >= 0 &&
            cross(next.points[t[2]], next.points[t[0]], point) >= 0)
            holder = static_cast<int>(i);
    }
    for (const auto& [e, count] : uses) {
        // Inside the mesh only a point right on the line counts; the outer edge also attracts.
        double t = 0;
        const Vec2 on = closestOn(next.points[e.first], next.points[e.second], point, t);
        const double d = distance(on, point);
        if (d < (count == 1 ? nearest : std::min(nearest, 1e-3)) && t > 0.001 && t < 0.999) nearest = d, along = t, edge = e, onEdge = on;
    }
    if (edge.first >= 0) {
        next.points.push_back(onEdge);
        std::vector<std::array<int, 3>> added;
        std::erase_if(next.triangles, [&](const std::array<int, 3>& t) {
            for (int k = 0; k < 3; ++k)
                if (std::minmax(t[k], t[(k + 1) % 3]) == std::minmax(edge.first, edge.second)) {
                    added.push_back({t[k], index, t[(k + 2) % 3]});
                    added.push_back({index, t[(k + 1) % 3], t[(k + 2) % 3]});
                    return true;
                }
            return false;
        });
        next.triangles.insert(next.triangles.end(), added.begin(), added.end());
        mix = {{edge.first, 1 - along}, {edge.second, along}};
    } else if (holder >= 0) {
        const auto [a, b, c] = next.triangles[holder];
        const double area = cross(next.points[a], next.points[b], next.points[c]);
        if (area < 1e-9) return -1;
        mix = {{a, cross(next.points[b], next.points[c], point) / area}, {b, cross(next.points[c], next.points[a], point) / area},
               {c, cross(next.points[a], next.points[b], point) / area}};
        next.points.push_back(point);
        next.triangles[holder] = {a, b, index};
        next.triangles.push_back({b, c, index});
        next.triangles.push_back({c, a, index});
    } else {
        return -1;
    }
    improve(next, index);
    if (!next.weights.empty()) {
        std::map<int, double> sum;
        bool own = false;  // An empty entry means the slot's own bone, which only the caller knows.
        for (const Influence& m : mix) {
            own = own || next.weights[m.bone].empty();
            for (const Influence& i : next.weights[m.bone]) sum[i.bone] += i.weight * m.weight;
        }
        std::vector<Influence> weights;
        if (!own)
            for (const auto& [bone, weight] : sum) weights.push_back({bone, weight});
        next.weights.push_back(std::move(weights));
    }
    mesh = std::move(next);
    return index;
}

bool removePoint(Mesh& mesh, int index) {
    if (index < 0 || index >= static_cast<int>(mesh.points.size()) || mesh.points.size() < 4) return false;
    Mesh next = mesh;
    orient(next);
    std::map<int, int> after;  // The ring around the point, counterclockwise.
    std::erase_if(next.triangles, [&](const std::array<int, 3>& t) {
        for (int k = 0; k < 3; ++k)
            if (t[k] == index) {
                after[t[(k + 1) % 3]] = t[(k + 2) % 3];
                return true;
            }
        return false;
    });
    if (!after.empty()) {
        // On the outer edge the ring is open and starts at the point nothing leads to.
        int start = after.begin()->first;
        for (const auto& [from, to] : after)
            if (std::none_of(after.begin(), after.end(), [&, f = from](const auto& e) { return e.second == f; })) start = from;
        std::vector<int> ring{start};
        while (after.contains(ring.back()) && ring.size() <= after.size()) {
            const int to = after[ring.back()];
            if (to == start) break;
            ring.push_back(to);
        }
        // Cut off one corner after the other. What bulges outwards at the edge stays open.
        while (ring.size() >= 3) {
            const size_t n = ring.size();
            size_t best = n;
            double widest = 1e-9;
            for (size_t i = 0; i < n; ++i) {
                const int a = ring[(i + n - 1) % n], b = ring[i], c = ring[(i + 1) % n];
                const Vec2 pa = next.points[a], pb = next.points[b], pc = next.points[c];
                const double area = cross(pa, pb, pc);
                if (area <= 1e-9) continue;
                const bool clear = std::none_of(ring.begin(), ring.end(), [&](int o) {
                    const Vec2 p = next.points[o];
                    return o != a && o != b && o != c && cross(pa, pb, p) >= 0 && cross(pb, pc, p) >= 0 && cross(pc, pa, p) >= 0;
                });
                // Prefer well shaped corners.
                const double quality = area / (std::pow(distance(pa, pb), 2) + std::pow(distance(pb, pc), 2) + std::pow(distance(pc, pa), 2));
                if (clear && quality > widest) widest = quality, best = i;
            }
            if (best == n) break;
            next.triangles.push_back({ring[(best + n - 1) % n], ring[best], ring[(best + 1) % n]});
            ring.erase(ring.begin() + static_cast<long>(best));
        }
    }
    if (next.triangles.empty()) return false;
    next.points.erase(next.points.begin() + index);
    if (!next.weights.empty()) next.weights.erase(next.weights.begin() + index);
    for (auto& t : next.triangles)
        for (int& i : t)
            if (i > index) --i;
    mesh = std::move(next);
    return true;
}

bool canMovePoint(const Mesh& mesh, int index, Vec2 to) {
    for (const auto& t : mesh.triangles) {
        if (std::find(t.begin(), t.end(), index) == t.end()) continue;
        const auto at = [&](int i) { return i == index ? to : mesh.points[i]; };
        const double before = cross(mesh.points[t[0]], mesh.points[t[1]], mesh.points[t[2]]), now = cross(at(t[0]), at(t[1]), at(t[2]));
        if (before * now <= 0) return false;
    }
    return true;
}

Mesh traceMesh(const std::vector<float>& alpha, int width, int height, double unitWidth, double unitHeight, double spacing) {
    // Work on a coarse grid: cells are full when anything near them is visible.
    const double toX = unitWidth / width, toY = unitHeight / height;
    const double cell = std::max({spacing / 6, toX, toY, std::max(unitWidth, unitHeight) / 400});
    const int columns = static_cast<int>(std::ceil(unitWidth / cell)) + 4, rows = static_cast<int>(std::ceil(unitHeight / cell)) + 4;
    std::vector<char> full(static_cast<size_t>(columns) * rows);
    const auto filled = [&](int x, int y) { return x >= 0 && y >= 0 && x < columns && y < rows && full[y * columns + x]; };
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
            if (alpha[static_cast<size_t>(y) * width + x] > 0.02f)
                full[(static_cast<int>(y * toY / cell) + 2) * columns + static_cast<int>(x * toX / cell) + 2] = 1;
    const std::vector<char> exact = full;
    for (int y = 0; y < rows; ++y)
        for (int x = 0; x < columns; ++x)
            for (int dy = -1; dy <= 1 && !full[y * columns + x]; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    if (x + dx >= 0 && y + dy >= 0 && x + dx < columns && y + dy < rows && exact[(y + dy) * columns + x + dx]) full[y * columns + x] = 1;

    // Follow the border of every filled area, with the filled side on the left.
    std::multimap<std::pair<int, int>, std::pair<int, int>> border;
    for (int y = 0; y < rows; ++y)
        for (int x = 0; x < columns; ++x) {
            if (!filled(x, y)) continue;
            if (!filled(x, y + 1)) border.insert({{x, y + 1}, {x + 1, y + 1}});
            if (!filled(x + 1, y)) border.insert({{x + 1, y + 1}, {x + 1, y}});
            if (!filled(x, y - 1)) border.insert({{x + 1, y}, {x, y}});
            if (!filled(x - 1, y)) border.insert({{x, y}, {x, y + 1}});
        }
    std::vector<std::vector<Vec2>> outlines;
    const auto place = [&](std::pair<int, int> corner) {
        return Vec2{(corner.first - 2) * cell - unitWidth / 2, unitHeight / 2 - (corner.second - 2) * cell};
    };
    while (!border.empty()) {
        std::vector<Vec2> line;
        const auto start = border.begin()->first;
        for (auto at = start;;) {
            const auto next = border.find(at);
            if (next == border.end()) break;
            line.push_back(place(at));
            at = next->second;
            border.erase(next);
            if (at == start) break;
        }
        double area = 0;
        for (size_t i = 0; i < line.size(); ++i) area += line[i].x * line[(i + 1) % line.size()].y - line[(i + 1) % line.size()].x * line[i].y;
        if (area / 2 > spacing * spacing * 0.05) outlines.push_back(std::move(line));  // Holes run the other way round and are filled.
    }

    Mesh mesh;
    std::vector<std::vector<Vec2>> polygons;
    for (std::vector<Vec2>& line : outlines) {
        // Round off the stairs, then keep the corners that matter and fill long edges up.
        for (int pass = 0; pass < 2; ++pass) {
            const std::vector<Vec2> old = line;
            for (size_t i = 0; i < line.size(); ++i) {
                const Vec2 a = old[(i + old.size() - 1) % old.size()], c = old[(i + 1) % old.size()];
                line[i] = {(a.x + 2 * old[i].x + c.x) / 4, (a.y + 2 * old[i].y + c.y) / 4};
            }
        }
        line.push_back(line.front());
        std::vector<bool> keep(line.size());
        const size_t half = line.size() / 2;
        keep.front() = keep.back() = keep[half] = true;
        simplify(line, 0, half, cell * 0.6, keep);
        simplify(line, half, line.size() - 1, cell * 0.6, keep);
        std::vector<Vec2> corners, polygon;
        for (size_t i = 0; i + 1 < line.size(); ++i)
            if (keep[i]) corners.push_back(line[i]);
        for (size_t i = 0; i < corners.size(); ++i) {
            const Vec2 a = corners[i], b = corners[(i + 1) % corners.size()];
            const int parts = std::max(1, static_cast<int>(std::lround(distance(a, b) / spacing)));
            for (int k = 0; k < parts; ++k) polygon.push_back({a.x + (b.x - a.x) * k / parts, a.y + (b.y - a.y) * k / parts});
        }
        polygons.push_back(std::move(polygon));
    }
    for (const auto& polygon : polygons) mesh.points.insert(mesh.points.end(), polygon.begin(), polygon.end());
    // Inside, rows of evenly spread points, each row shifted by half a step.
    const double step = spacing, rise = spacing * 0.866;
    int row = 0;
    for (double y = -unitHeight / 2 + rise / 2; y < unitHeight / 2; y += rise, ++row)
        for (double x = -unitWidth / 2 + (row % 2 ? step / 2 : step / 4); x < unitWidth / 2; x += step) {
            const Vec2 p{x, y};
            bool within = false, close = false;
            for (const auto& polygon : polygons) {
                within = within || inside(polygon, p);
                for (size_t i = 0; i < polygon.size() && !close; ++i) {
                    double t = 0;
                    close = distance(p, closestOn(polygon[i], polygon[(i + 1) % polygon.size()], p, t)) < spacing * 0.55;
                }
            }
            if (within && !close) mesh.points.push_back(p);
        }
    mesh.triangles = triangulate(mesh.points);
    // Triangles that bridge a gap between parts of the outline are cut away.
    std::erase_if(mesh.triangles, [&](const std::array<int, 3>& t) {
        const Vec2 a = mesh.points[t[0]], b = mesh.points[t[1]], c = mesh.points[t[2]], m{(a.x + b.x + c.x) / 3, (a.y + b.y + c.y) / 3};
        return std::none_of(polygons.begin(), polygons.end(), [&](const auto& polygon) { return inside(polygon, m); });
    });
    if (mesh.triangles.empty()) return {};
    for (Vec2& p : mesh.points) p = {std::round(p.x * 100) / 100, std::round(p.y * 100) / 100};
    return mesh;
}

}  // namespace kukla
