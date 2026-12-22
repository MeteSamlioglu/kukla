#include "check.h"
#include "document.h"
#include "mesh.h"
#include "mirror.h"

using namespace kukla;

static void transforms() {
    Skeleton s;
    Bone a;
    a.name = "a"; a.x = 10; a.y = 5; a.rotation = 90; a.scaleX = 2;
    Bone b;
    b.name = "b"; b.parent = 0; b.x = 3; b.y = 4; b.rotation = -90; b.length = 7;
    s.bones = {a, b};
    const auto w = s.worldTransforms();
    // a's X axis points up with scale 2, its Y axis points left.
    CHECK_NEAR(w[1].x, 6);
    CHECK_NEAR(w[1].y, 11);
    const Vec2 tip = w[1].apply({7, 0});
    CHECK_NEAR(tip.x, 13);
    CHECK_NEAR(tip.y, 11);
    const Vec2 back = w[1].inverse().apply(tip);
    CHECK_NEAR(back.x, 7);
    CHECK_NEAR(back.y, 0);

    Bone sheared;
    sheared.shearY = -45;
    const Vec2 up = sheared.local().apply({0, 1});
    CHECK_NEAR(up.x, std::sqrt(0.5));
    CHECK_NEAR(up.y, std::sqrt(0.5));
    Bone flat;
    flat.scaleX = 0;
    CHECK(!flat.local().invertible());
}

static void commands() {
    Document d;
    d.execute({{"op", "create_bone"}, {"name", "root"}});
    d.execute({{"op", "create_bone"}, {"name", "x"}, {"parent", "root"}});
    d.execute({{"op", "create_bone"}, {"name", "keep"}, {"parent", "root"}});
    d.execute({{"op", "create_bone"}, {"name", "xx"}, {"parent", "x"}});
    d.execute({{"op", "create_bone"}, {"name", "keep2"}, {"parent", "keep"}});
    d.execute({{"op", "delete_bone"}, {"name", "x"}});
    CHECK(d.skeleton().bones.size() == 3);
    CHECK(d.skeleton().bones[d.skeleton().find("keep2")].parent == d.skeleton().find("keep"));
    d.undo();
    CHECK(d.skeleton().bones.size() == 5);
    d.redo();
    CHECK(d.skeleton().bones.size() == 3);

    const Json before = toJson(d.skeleton());
    CHECK_THROWS(d.execute({{"op", "create_bone"}, {"name", "root"}}));
    CHECK_THROWS(d.execute({{"op", "create_bone"}, {"name", ""}}));
    CHECK_THROWS(d.execute({{"op", "create_bone"}, {"name", "n"}, {"parent", "nope"}}));
    CHECK_THROWS(d.execute({{"op", "set_bone"}, {"name", "root"}, {"rotaton", 1}}));
    CHECK_THROWS(d.execute({{"op", "set_bone"}, {"name", "root"}, {"length", -1}}));
    CHECK_THROWS(d.execute({{"op", "set_bone"}, {"name", "root"}, {"x", "1"}}));
    CHECK_THROWS(d.execute({{"op", "explode"}}));
    CHECK_THROWS(d.executeAll(Json::parse(
        R"([{"op":"set_bone","name":"root","x":5},{"op":"delete_bone","name":"nope"}])")));
    CHECK(toJson(d.skeleton()) == before);
}

static void merging() {
    Document d;
    d.execute({{"op", "create_bone"}, {"name", "a"}});
    for (int i = 1; i <= 5; ++i) d.execute({{"op", "set_bone"}, {"name", "a"}, {"x", i}}, "drag");
    d.endMerge();
    d.execute({{"op", "set_bone"}, {"name", "a"}, {"x", 9}}, "drag");
    d.undo();
    CHECK_NEAR(d.skeleton().bones[0].x, 5);
    d.undo();
    CHECK_NEAR(d.skeleton().bones[0].x, 0);
    CHECK(d.skeleton().bones.size() == 1);
}

static void files() {
    const auto path = tempFile();
    Document d;
    CHECK(!d.dirty());
    d.execute({{"op", "create_bone"}, {"name", "kol"}, {"rotation", 0.1}, {"scaleY", -1}});
    CHECK(d.dirty());
    d.save(path);
    CHECK(!d.dirty());
    Document e;
    e.load(path);
    CHECK(toJson(e.skeleton()) == toJson(d.skeleton()));
    CHECK(!e.dirty());
    d.undo();
    CHECK(d.dirty());
    std::filesystem::remove(path);
    CHECK_THROWS(e.load(path));
    CHECK(e.skeleton().bones.size() == 1);

    CHECK_THROWS(fromJson(Json::parse(R"({"format":"kukla","version":2,"bones":[]})")));
    CHECK_THROWS(fromJson(Json::parse(R"({"format":"kukla","version":1,"bones":[],"meshes":[]})")));
    // A child listed before its parent.
    CHECK_THROWS(fromJson(Json::parse(
        R"({"format":"kukla","version":1,"bones":[{"name":"b","parent":"a"},{"name":"a"}]})")));
}

static void animations() {
    Curve bezier{Curve::Type::Bezier, 0.42, 0, 0.58, 1};
    CHECK_NEAR(bezier.evaluate(0), 0);
    CHECK_NEAR(bezier.evaluate(0.5), 0.5);
    CHECK_NEAR(bezier.evaluate(1), 1);
    CHECK(bezier.evaluate(0.2) < 0.1);
    // With handles on the diagonal the curve is a straight line.
    CHECK_NEAR((Curve{Curve::Type::Bezier, 1 / 3., 1 / 3., 2 / 3., 2 / 3.}.evaluate(0.3)), 0.3);

    Document d;
    d.executeAll(Json::parse(R"([
        {"op":"create_bone","name":"a","rotation":10,"scaleX":2},
        {"op":"create_bone","name":"b"},
        {"op":"create_animation","name":"idle","duration":1},
        {"op":"set_key","animation":"idle","bone":"a","channel":"rotation","time":1.5,"value":40},
        {"op":"set_key","animation":"idle","bone":"a","channel":"rotation","time":0.5,"value":20},
        {"op":"set_key","animation":"idle","bone":"a","channel":"scaleX","time":0,"value":0.5,"curve":"stepped"},
        {"op":"set_key","animation":"idle","bone":"a","channel":"scaleX","time":1,"value":3},
        {"op":"set_key","animation":"idle","bone":"b","channel":"x","time":0,"value":7}])"));
    const auto at = [&](double t) { return d.skeleton().pose(d.skeleton().findAnimation("idle"), t); };
    CHECK_NEAR(d.skeleton().animations[0].duration, 1.5);
    CHECK_NEAR(at(0).bones[0].rotation, 30);
    CHECK_NEAR(at(1).bones[0].rotation, 40);
    CHECK_NEAR(at(9).bones[0].rotation, 50);
    CHECK_NEAR(at(0.99).bones[0].scaleX, 1);
    CHECK_NEAR(at(1).bones[0].scaleX, 6);
    CHECK_NEAR(d.skeleton().pose(nullptr, 1).bones[0].rotation, 10);
    CHECK(toJson(fromJson(toJson(d.skeleton()))) == toJson(d.skeleton()));

    const auto fails = [&](const char* command) { CHECK_THROWS(d.execute(Json::parse(command))); };
    fails(R"({"op":"set_duration","name":"idle","duration":1})");
    fails(R"({"op":"set_duration","name":"idle","duration":0})");
    fails(R"({"op":"set_key","animation":"idle","bone":"a","channel":"rotation","time":-1,"value":0})");
    fails(R"({"op":"set_key","animation":"idle","bone":"a","channel":"rotation","time":0,"value":0,"curve":[2,0,1,1]})");
    fails(R"({"op":"move_key","animation":"idle","bone":"a","channel":"rotation","time":0.5,"to":1.5})");
    fails(R"({"op":"delete_key","animation":"idle","bone":"a","channel":"rotation","time":0.6})");

    d.execute(Json::parse(R"({"op":"move_key","animation":"idle","bone":"a","channel":"rotation","time":0.5,"to":0.7})"));
    CHECK_NEAR(d.skeleton().animations[0].tracks[0].keys[0].time, 0.7);
    d.execute(Json::parse(R"({"op":"delete_key","animation":"idle","bone":"b","channel":"x","time":0})"));
    CHECK(d.skeleton().animations[0].tracks.size() == 2);
    d.undo();
    // Deleting a bone drops its tracks and keeps the others pointing at the right bone.
    d.execute({{"op", "delete_bone"}, {"name", "a"}});
    CHECK(d.skeleton().animations[0].tracks.size() == 1);
    CHECK(d.skeleton().animations[0].tracks[0].target == 0);
    CHECK_NEAR(at(0).bones[0].x, 7);
}

static void slots() {
    Document d;
    d.executeAll(Json::parse(R"([
        {"op":"create_bone","name":"root"},{"op":"create_bone","name":"arm","parent":"root","x":10,"rotation":90},
        {"op":"create_slot","name":"body","bone":"root","attachment":"body","color":[1,0.5,1,1]},
        {"op":"create_slot","name":"arm","bone":"arm"},
        {"op":"create_slot","name":"hat","bone":"root"},
        {"op":"create_skin","name":"winter"},
        {"op":"set_attachment","slot":"body","name":"body","image":"a.png","width":10,"height":4,"x":1,"rotation":90},
        {"op":"set_attachment","slot":"body","name":"body","skin":"winter","image":"b.png","width":10,"height":4},
        {"op":"create_animation","name":"a","duration":2},
        {"op":"set_key","animation":"a","slot":"body","channel":"green","time":0,"value":0.5},
        {"op":"set_key","animation":"a","slot":"hat","channel":"alpha","time":0,"value":0.25},
        {"op":"set_attachment_key","animation":"a","slot":"body","time":1,"attachment":""},
        {"op":"set_draw_order_key","animation":"a","time":1,"order":["hat","body","arm"]},
        {"op":"set_event","animation":"a","time":1,"name":"step","number":2}])"));
    const auto& s = d.skeleton();
    const auto at = [&](double t) { return s.pose(&s.animations[0], t); };
    CHECK_NEAR(at(0).slots[0].color[1], 0.25);
    CHECK(at(0.9).slots[0].attachment == "body" && at(1).slots[0].attachment.empty());
    CHECK((at(0.9).drawOrder == std::vector<int>{0, 1, 2}) && (at(1).drawOrder == std::vector<int>{2, 0, 1}));
    CHECK(s.attachment(0, "body", "winter")->image == "b.png");
    CHECK(s.attachment(0, "body", "missing")->image == "a.png");
    CHECK(!s.attachment(1, "body", "winter"));
    // 10 wide, 4 high, turned 90 degrees around (1, 0).
    const Vec2 corner = s.attachment(0, "body", "")->placement().apply({-5, -2});
    CHECK_NEAR(corner.x, 3);
    CHECK_NEAR(corner.y, -5);
    CHECK(toJson(fromJson(toJson(s))) == toJson(s));

    // Reordering slots must not change what each reference means.
    d.execute({{"op", "move_slot"}, {"name", "hat"}, {"to", 0}});
    CHECK(s.slots[0].name == "hat" && s.slots[1].name == "body");
    CHECK_NEAR(at(0).slots[0].color[3], 0.25);
    CHECK_NEAR(at(0).slots[1].color[1], 0.25);
    CHECK((at(1).drawOrder == std::vector<int>{0, 1, 2}));
    CHECK(s.attachment(1, "body", "")->image == "a.png");

    const auto fails = [&](const char* command) { CHECK_THROWS(d.execute(Json::parse(command))); };
    fails(R"({"op":"set_draw_order_key","animation":"a","time":0,"order":["hat"]})");
    fails(R"({"op":"set_draw_order_key","animation":"a","time":0,"order":["hat","hat","arm"]})");
    fails(R"({"op":"set_key","animation":"a","bone":"root","channel":"red","time":0,"value":1})");
    fails(R"({"op":"set_attachment","slot":"arm","name":"x","image":"x.png"})");
    fails(R"({"op":"set_slot","name":"arm","color":[1,1,1,2]})");
    fails(R"({"op":"delete_skin","name":"default"})");
    fails(R"({"op":"set_duration","name":"a","duration":0.5})");
    fails(R"({"op":"delete_event","animation":"a","time":0,"name":"step"})");

    // Deleting a bone takes its slots along.
    d.execute({{"op", "delete_bone"}, {"name", "arm"}});
    CHECK(s.slots.size() == 2 && (at(1).drawOrder == std::vector<int>{0, 1}));
    CHECK(toJson(fromJson(toJson(s))) == toJson(s));
}

static void meshes() {
    Document d;
    d.executeAll(Json::parse(R"([
        {"op":"create_bone","name":"up","length":50,"x":5,"rotation":90},
        {"op":"create_bone","name":"tip","parent":"up","length":50,"x":50},
        {"op":"create_slot","name":"arm","bone":"up","attachment":"arm"},
        {"op":"set_attachment","slot":"arm","name":"arm","image":"a.png","width":100,"height":20,"x":50},
        {"op":"create_animation","name":"bend","duration":1},
        {"op":"set_key","animation":"bend","bone":"tip","channel":"rotation","time":0,"value":90}])"));
    const auto& s = d.skeleton();
    const auto points = [&](const Animation* a, double t = 0) {
        const Pose pose = s.pose(a, t);
        return s.worldPoints(0, *s.attachment(0, "arm", ""), pose, worldTransforms(pose.bones));
    };
    const auto rectangle = points(nullptr);
    CHECK(rectangle.size() == 4);
    CHECK_NEAR(rectangle[0].x, 15);
    CHECK_NEAR(rectangle[0].y, 0);
    CHECK_NEAR(rectangle[2].x, -5);
    CHECK_NEAR(rectangle[2].y, 100);

    d.execute(Json::parse(R"({"op":"grid_mesh","slot":"arm","name":"arm","columns":4,"rows":1})"));
    CHECK(points(nullptr).size() == 10 && s.attachment(0, "arm", "")->mesh.triangles.size() == 8);
    d.execute(Json::parse(R"({"op":"auto_weights","slot":"arm","name":"arm","bones":["up","tip"]})"));
    for (const auto& w : s.attachment(0, "arm", "")->mesh.weights) {
        double sum = 0;
        for (const Influence& i : w) sum += i.weight;
        CHECK_NEAR(sum, 1);
    }
    // Weights change nothing in the setup pose, even after the setup pose itself is edited.
    CHECK_NEAR(points(nullptr)[4].x, 15);
    CHECK_NEAR(points(nullptr)[4].y, 100);
    // Bending the tip by 90 degrees moves the far end to the left; the near end stays.
    const auto bent = points(&s.animations[0]);
    CHECK(std::hypot(bent[0].x - 15, bent[0].y - 0) < 1.5);
    CHECK(std::hypot(bent[4].x - -45, bent[4].y - 60) < 1.5);
    CHECK(toJson(fromJson(toJson(s))) == toJson(s));

    // Deform offsets are in image space, so +y points left in the world here.
    Json offsets = Json::array();
    for (int i = 0; i < 10; ++i) offsets.push_back({0, i == 0 ? 8 : 0});
    d.execute({{"op", "create_animation"}, {"name", "puff"}, {"duration", 1}});
    Json key{{"op", "set_deform_key"}, {"animation", "puff"}, {"slot", "arm"}, {"attachment", "arm"}, {"time", 1}, {"offsets", offsets}};
    d.execute(key);
    key["time"] = 0;
    key["offsets"][0] = {0, 0};
    d.execute(key);
    CHECK_NEAR(points(&s.animations[1], 0.5)[0].x, 11);
    CHECK_NEAR(points(&s.animations[1], 0.5)[1].x, 15);
    CHECK(toJson(fromJson(toJson(s))) == toJson(s));

    const auto fails = [&](const char* command) { CHECK_THROWS(d.execute(Json::parse(command))); };
    fails(R"({"op":"grid_mesh","slot":"arm","name":"arm","columns":2,"rows":2})");  // Deform keys would not fit.
    fails(R"({"op":"delete_attachment","slot":"arm","name":"arm"})");
    fails(R"({"op":"set_mesh","slot":"arm","name":"arm","points":[[0,0],[1,0],[0,1]],"triangles":[[0,1,3]]})");
    fails(R"({"op":"set_mesh","slot":"arm","name":"arm","points":[[0,0],[1,0],[0,1]],"triangles":[[0,1,2]],"weights":[{}]})");
    fails(R"({"op":"set_deform_key","animation":"puff","slot":"arm","attachment":"arm","time":0,"offsets":[[0,0]]})");

    d.execute({{"op", "delete_bone"}, {"name", "tip"}});
    for (const auto& w : s.attachment(0, "arm", "")->mesh.weights)
        for (const Influence& i : w) CHECK(i.bone == 0);
    CHECK_NEAR(points(nullptr)[4].y, 100);
    CHECK(toJson(fromJson(toJson(s))) == toJson(s));
}

static void ik() {
    Document d;
    d.executeAll(Json::parse(R"([
        {"op":"create_bone","name":"body","x":7,"y":3,"rotation":30,"scaleX":2,"scaleY":-2},
        {"op":"create_bone","name":"arm","parent":"body","length":30,"x":5,"rotation":20},
        {"op":"create_bone","name":"hand","parent":"arm","length":20,"x":30,"y":4,"rotation":-50,"scaleX":1.5},
        {"op":"create_bone","name":"goal","x":60,"y":-40},
        {"op":"create_ik","name":"reach","bone":"hand","target":"goal","chain":2},
        {"op":"create_animation","name":"a","duration":1},
        {"op":"set_key","animation":"a","bone":"goal","channel":"x","time":0,"value":-90}])"));
    const auto& s = d.skeleton();
    const auto miss = [&](const Animation* a) {
        const auto w = worldTransforms(s.pose(a, 0).bones);
        const Vec2 tip = w[2].apply({20, 0});
        return std::hypot(tip.x - w[3].x, tip.y - w[3].y);
    };
    // Reaches in a turned, scaled and mirrored parent, and follows an animated target.
    CHECK_NEAR(miss(nullptr), 0);
    CHECK_NEAR(miss(&s.animations[0]), 0);
    const auto up = worldTransforms(s.pose(nullptr, 0).bones)[2];
    d.execute({{"op", "set_ik"}, {"name", "reach"}, {"bendUp", false}});
    const auto down = worldTransforms(s.pose(nullptr, 0).bones)[2];
    CHECK_NEAR(miss(nullptr), 0);
    CHECK(std::hypot(up.x - down.x, up.y - down.y) > 5);
    CHECK(toJson(fromJson(toJson(s))) == toJson(s));
    // Out of reach: straight towards the target.
    d.execute({{"op", "set_bone"}, {"name", "goal"}, {"x", 5000}, {"y", 0}});
    CHECK(std::isfinite(miss(nullptr)));
    d.execute({{"op", "set_ik"}, {"name", "reach"}, {"mix", 0}});
    CHECK_NEAR(s.pose(nullptr, 0).bones[1].rotation, 20);
    CHECK_THROWS(d.execute({{"op", "set_ik"}, {"name", "reach"}, {"target", "hand"}}));
    CHECK_THROWS(d.execute({{"op", "set_ik"}, {"name", "reach"}, {"bone", "body"}}));
    d.execute({{"op", "delete_bone"}, {"name", "goal"}});
    CHECK(s.iks.empty());
}

static double meshArea(const Mesh& mesh) {
    double sum = 0;
    for (const auto& t : mesh.triangles) {
        const Vec2 a = mesh.points[t[0]], b = mesh.points[t[1]], c = mesh.points[t[2]];
        const double area = ((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x)) / 2;
        CHECK(area > 0);
        sum += area;
    }
    return sum;
}

static void meshEditing() {
    // Adding points anywhere, then taking them out again, never tears or folds the mesh.
    Mesh mesh{{{0, 0}, {100, 0}, {100, 100}, {0, 100}}, {{0, 1, 2}, {0, 2, 3}}, {}};
    std::vector<Influence> mix;
    unsigned seed = 1;
    const auto random = [&] { return (seed = seed * 1103515245 + 12345) / 65536 % 10000 / 100.0; };
    for (int i = 0; i < 200; ++i) {
        insertPoint(mesh, {random(), random()}, 0.5, mix);
        double sum = 0;
        for (const Influence& m : mix) sum += m.weight;
        CHECK_NEAR(sum, 1);
        CHECK(std::abs(meshArea(mesh) - 10000) < 0.01);
    }
    CHECK(insertPoint(mesh, {150, 50}, 1, mix) < 0);
    while (mesh.points.size() > 4) {
        CHECK(removePoint(mesh, static_cast<int>(mesh.points.size()) - 1));
        CHECK(std::abs(meshArea(mesh) - 10000) < 0.01);
    }
    CHECK(mesh.triangles.size() == 2);
    CHECK(removePoint(mesh, 1) && std::abs(meshArea(mesh) - 5000) < 0.01);
    CHECK(!removePoint(mesh, 0));

    // A traced ring segment covers everything visible and leaves the gap in it open.
    const int size = 200;
    std::vector<float> alpha(size * size);
    const auto visible = [&](int x, int y) { const double r = std::hypot(x - 100.0, y - 100.0); return r < 90 && r > 45 && !(y > 100 && std::abs(x - 100) < 30); };
    for (int y = 0; y < size; ++y)
        for (int x = 0; x < size; ++x) alpha[y * size + x] = visible(x, y);
    for (const double spacing : {15.0, 30.0, 45.0}) {
        const Mesh traced = traceMesh(alpha, size, size, 400, 400, spacing);
        meshArea(traced);
        const auto covered = [&](int x, int y) {
            const Vec2 p{x * 2.0 + 1 - 200, 200 - y * 2.0 - 1};
            for (const auto& t : traced.triangles) {
                bool in = true;
                for (int k = 0; k < 3; ++k) {
                    const Vec2 a = traced.points[t[k]], b = traced.points[t[(k + 1) % 3]];
                    in = in && (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x) >= -1e-6;
                }
                if (in) return true;
            }
            return false;
        };
        int missed = 0;
        for (int y = 0; y < size; ++y)
            for (int x = 0; x < size; ++x)
                if (visible(x, y) && !covered(x, y)) ++missed;
        if (missed) std::cerr << "spacing " << spacing << ": " << missed << " missed, " << traced.points.size() << " points\n";
        CHECK(missed == 0);
        CHECK(!covered(100, 180) && !covered(2, 2));
        CHECK(traced.points.size() < 600);
    }
    CHECK(traceMesh(std::vector<float>(100), 10, 10, 10, 10, 3).points.empty());

    // Weights and deform keys follow the points.
    Document doc;
    doc.executeAll(Json::parse(R"([
        {"op":"create_bone","name":"a"},{"op":"create_bone","name":"b","parent":"a"},
        {"op":"create_slot","name":"s","bone":"a","attachment":"m"},
        {"op":"set_attachment","slot":"s","name":"m","image":"m.png","width":10,"height":10},
        {"op":"grid_mesh","slot":"s","name":"m","columns":1,"rows":1},
        {"op":"set_weights","slot":"s","name":"m","weights":[{"a":1},{"b":1},{"b":1},{"a":1}]},
        {"op":"create_animation","name":"x","duration":1},
        {"op":"set_deform_key","animation":"x","slot":"s","attachment":"m","time":0,"offsets":[[0,0],[4,0],[4,0],[0,0]]},
        {"op":"add_mesh_point","slot":"s","name":"m","point":[0,-5]}])"));
    const auto& now = [&]() -> const Mesh& { return doc.skeleton().skins[0].entries[0].attachment.mesh; };
    CHECK(now().points.size() == 5 && now().weights[4].size() == 2);
    CHECK_NEAR(now().weights[4][0].weight, 0.5);
    CHECK_NEAR(doc.skeleton().animations[0].deforms[0].keys[0].offsets[4].x, 2);
    CHECK_THROWS(doc.execute(Json::parse(R"({"op":"move_mesh_point","slot":"s","name":"m","index":4,"point":[0,50]})")));
    doc.execute(Json::parse(R"({"op":"move_mesh_point","slot":"s","name":"m","index":4,"point":[1,-4]})"));
    doc.execute(Json::parse(R"({"op":"delete_mesh_point","slot":"s","name":"m","index":0})"));
    CHECK(now().points.size() == 4 && doc.skeleton().animations[0].deforms[0].keys[0].offsets.size() == 4);
}

static void mirroring() {
    CHECK(mirrorName("arm_left_2") == "arm_right_2" && mirrorName("R_hand") == "L_hand" && mirrorName("sol kol") == "sag kol");
    CHECK(mirrorName("ball") == "ball" && mirrorName("leftover") == "leftover");
    Document doc;
    doc.executeAll(Json::parse(R"([
        {"op":"create_bone","name":"root","x":10},
        {"op":"create_bone","name":"torso","parent":"root","y":50,"rotation":80,"length":100},
        {"op":"create_bone","name":"arm_left","parent":"torso","x":90,"y":30,"rotation":70,"length":40},
        {"op":"create_bone","name":"hand_left","parent":"arm_left","x":40,"y":3,"rotation":-20,"length":20},
        {"op":"set_physics","bone":"hand_left"},
        {"op":"create_slot","name":"arm_left","bone":"arm_left","attachment":"arm"},
        {"op":"set_attachment","slot":"arm_left","name":"arm","image":"a.png","width":60,"height":20,"x":25,"y":4,"rotation":15},
        {"op":"grid_mesh","slot":"arm_left","name":"arm","columns":3,"rows":1},
        {"op":"auto_weights","slot":"arm_left","name":"arm","bones":["arm_left","hand_left"]},
        {"op":"mirror_bone","name":"arm_left"}])"));
    const Skeleton& s = doc.skeleton();
    CHECK(s.bones.size() == 6 && s.physics.size() == 2 && s.slots.size() == 2);
    const auto world = s.worldTransforms();
    const int arm = s.find("arm_right"), hand = s.find("hand_right");
    CHECK(std::abs(world[hand].x - (20 - world[3].x)) < 0.01 && std::abs(world[hand].y - world[3].y) < 0.01);
    // Every mesh point mirrors its twin, also after both arms moved.
    Pose pose = s.pose(nullptr, 0);
    const auto points = [&](int slot) { return s.worldPoints(slot, *s.attachment(slot, "arm", ""), pose, worldTransforms(pose.bones)); };
    for (int round = 0; round < 2; ++round) {
        const auto a = points(0), b = points(1);
        CHECK(a.size() == b.size());
        for (size_t i = 0; i < a.size(); ++i) CHECK(std::abs(a[i].x + b[i].x - 20) < 0.02 && std::abs(a[i].y - b[i].y) < 0.02);
        for (const auto& [left, right] : {std::pair{2, arm}, std::pair{3, hand}}) {
            pose.bones[left].rotation += 33;
            pose.bones[right].rotation += 33 * mirrorSign(s, left, right, Channel::Rotation);
        }
        pose.bones[3].y += 5;
        pose.bones[hand].y += 5 * mirrorSign(s, 3, hand, Channel::Y);
    }
    CHECK(mirrorSign(s, 3, hand, Channel::X) == 1 && mirrorSign(s, 3, hand, Channel::Y) == -1 && mirrorSign(s, 0, 0, Channel::X) == -1);
    CHECK_THROWS(doc.execute(Json::parse(R"({"op":"mirror_bone","name":"arm_left"})")));
}

static void clipping() {
    Document doc;
    doc.executeAll(Json::parse(R"([
        {"op":"create_bone","name":"a"},{"op":"create_bone","name":"b"},
        {"op":"create_slot","name":"pupil","bone":"b","attachment":"p"},{"op":"create_slot","name":"white","bone":"a","attachment":"w"},
        {"op":"set_attachment","slot":"pupil","name":"p","image":"p.png","width":20,"height":20},
        {"op":"set_attachment","slot":"white","name":"w","image":"w.png","width":100,"height":100},
        {"op":"grid_mesh","slot":"white","name":"w","columns":4,"rows":3},
        {"op":"set_slot","name":"pupil","clip":"white"}])"));
    const auto drawn = [&](double x, double scale) {  // Area, and whether textures still fit their places.
        Pose pose = doc.skeleton().pose(nullptr, 0);
        const int slot = doc.skeleton().findSlot("pupil");
        pose.bones[1].x = x;
        pose.bones[0].scaleX = scale;
        const auto points = doc.skeleton().drawPoints(slot, pose, worldTransforms(pose.bones), "");
        double area = 0;
        for (size_t i = 0; i < points.size(); i += 3) {
            const Vec2 a = points[i].position, b = points[i + 1].position, c = points[i + 2].position;
            area += std::abs((b.x - a.x) * (c.y - a.y) - (b.y - a.y) * (c.x - a.x)) / 2;
        }
        for (const DrawPoint& p : points) CHECK(std::abs(p.texture.x - ((p.position.x - x) / 20 + 0.5)) < 1e-6 && std::abs(p.texture.y - (0.5 - p.position.y / 20)) < 1e-6);
        return area;
    };
    CHECK(std::abs(drawn(0, 1) - 400) < 1e-6 && std::abs(drawn(50, 1) - 200) < 1e-6 && drawn(80, 1) == 0);
    CHECK(std::abs(drawn(50, -1) - 200) < 1e-6 && std::abs(drawn(20, 0.4) - 200) < 1e-6);
    // The link survives saving, reordering and renaming, and goes with its slot.
    CHECK(toJson(fromJson(toJson(doc.skeleton()))) == toJson(doc.skeleton()));
    doc.executeAll(Json::parse(R"([{"op":"move_slot","name":"pupil","to":1},{"op":"rename_slot","name":"white","to":"ball"}])"));
    CHECK(doc.skeleton().slots[1].clip == 0 && std::abs(drawn(50, 1) - 200) < 1e-6);
    CHECK_THROWS(doc.execute(Json::parse(R"({"op":"set_slot","name":"pupil","clip":"pupil"})")));
    doc.execute(Json::parse(R"({"op":"delete_slot","name":"ball"})"));
    CHECK(doc.skeleton().slots[0].clip == -1);
}

int main() {
    transforms();
    commands();
    merging();
    files();
    animations();
    slots();
    meshes();
    ik();
    {   // Weights can be replaced without touching the mesh or its deform keys.
        Document doc;
        doc.executeAll(Json::parse(R"([
            {"op":"create_bone","name":"a"},{"op":"create_bone","name":"b","parent":"a"},
            {"op":"create_slot","name":"s","bone":"a","attachment":"m"},
            {"op":"set_attachment","slot":"s","name":"m","image":"m.png","width":10,"height":10},
            {"op":"grid_mesh","slot":"s","name":"m","columns":1,"rows":1},
            {"op":"create_animation","name":"x","duration":1},
            {"op":"set_deform_key","animation":"x","slot":"s","attachment":"m","time":0,"offsets":[[1,0],[0,0],[0,0],[0,0]]},
            {"op":"set_weights","slot":"s","name":"m","weights":[{"a":3,"b":1},{},{"b":1},{"a":1}]}])"));
        const Mesh& mesh = doc.skeleton().skins[0].entries[0].attachment.mesh;
        CHECK_NEAR(mesh.weights[0][0].weight, 0.75);
        CHECK(mesh.weights[1].empty() && doc.skeleton().animations[0].deforms.size() == 1);
        CHECK_THROWS(doc.execute(Json::parse(R"({"op":"set_weights","slot":"s","name":"m","weights":[{"a":1}]})")));
        CHECK_THROWS(doc.execute(Json::parse(R"({"op":"set_weights","slot":"s","name":"m","weights":[{"c":1},{},{},{}]})")));
    }

    meshEditing();
    mirroring();
    clipping();

    std::cout << (failures ? "FAILED\n" : "ok\n");
    return failures != 0;
}
