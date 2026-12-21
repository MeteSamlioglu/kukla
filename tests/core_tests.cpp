#include "check.h"
#include "document.h"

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
    const auto path = std::filesystem::temp_directory_path() / "kukla_core_test.json";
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
    CHECK_THROWS(fromJson(Json::parse(R"({"format":"kukla","version":1,"bones":[],"slots":[]})")));
    // A child listed before its parent.
    CHECK_THROWS(fromJson(Json::parse(
        R"({"format":"kukla","version":1,"bones":[{"name":"b","parent":"a"},{"name":"a"}]})")));
}

int main() {
    transforms();
    commands();
    merging();
    files();
    std::cout << (failures ? "FAILED\n" : "ok\n");
    return failures != 0;
}
