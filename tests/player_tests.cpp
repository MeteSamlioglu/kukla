#include "check.h"
#include "document.h"
#include "lint.h"
#include "player.h"

using namespace kukla;
using Type = Player::Event::Type;

static Document make() {
    Document d;
    d.executeAll(Json::parse(R"([
        {"op":"create_bone","name":"a","rotation":100},{"op":"create_bone","name":"b"},
        {"op":"create_slot","name":"s","bone":"a","attachment":"one"},
        {"op":"create_animation","name":"ten","duration":1},
        {"op":"set_key","animation":"ten","bone":"a","channel":"rotation","time":0,"value":10},
        {"op":"set_key","animation":"ten","bone":"a","channel":"scaleX","time":0,"value":2},
        {"op":"create_animation","name":"thirty","duration":1},
        {"op":"set_key","animation":"thirty","bone":"a","channel":"rotation","time":0,"value":30},
        {"op":"set_key","animation":"thirty","bone":"b","channel":"x","time":0,"value":8},
        {"op":"set_attachment_key","animation":"thirty","slot":"s","time":0,"attachment":"two"},
        {"op":"create_animation","name":"ramp","duration":2},
        {"op":"set_key","animation":"ramp","bone":"a","channel":"rotation","time":0,"value":0},
        {"op":"set_key","animation":"ramp","bone":"a","channel":"rotation","time":2,"value":20},
        {"op":"set_event","animation":"ramp","time":0,"name":"begin"},
        {"op":"set_event","animation":"ramp","time":1,"name":"middle"},
        {"op":"set_event","animation":"ramp","time":2,"name":"end"}])"));
    return d;
}

static std::string log(const std::vector<Player::Event>& events) {
    std::string out;
    for (const auto& e : events)
        out += (e.type == Type::Started ? "+" + e.animation : e.type == Type::Completed ? "-" + e.animation : e.key.name) + " ";
    return out;
}

int main() {
    const Document doc = make();
    const Skeleton& s = doc.skeleton();
    {  // Crossfade, including properties only one side has.
        Player p(s);
        p.play(0, "ten", true);
        p.update(0.1);
        CHECK_NEAR(p.pose().bones[0].rotation, 110);
        p.play(0, "thirty", true, 1);
        CHECK_NEAR(p.pose().bones[0].rotation, 110);
        p.update(0.25);
        CHECK_NEAR(p.pose().bones[0].rotation, 115);
        CHECK_NEAR(p.pose().bones[0].scaleX, 1.75);
        CHECK_NEAR(p.pose().bones[1].x, 2);
        CHECK(p.pose().slots[0].attachment == "one");
        // Interrupting a fade continues from the visible pose.
        p.play(0, "ten", true, 1);
        CHECK_NEAR(p.pose().bones[0].rotation, 115);
        p.update(5);
        CHECK_NEAR(p.pose().bones[0].rotation, 110);
        CHECK_NEAR(p.pose().bones[1].x, 0);
        p.play(0, "thirty", true, 1);
        p.update(0.6);
        CHECK(p.pose().slots[0].attachment == "two");
        p.stop(0, 1);
        p.update(2);
        CHECK_NEAR(p.pose().bones[0].rotation, 100);
        CHECK(p.pose().slots[0].attachment == "one");
    }
    {  // Layers.
        Player p(s);
        p.play(0, "ten", true);
        p.play(1, "thirty", true);
        CHECK_NEAR(p.pose().bones[0].rotation, 130);
        CHECK_NEAR(p.pose().bones[0].scaleX, 2);
        p.setAlpha(1, 0.5);
        CHECK_NEAR(p.pose().bones[0].rotation, 120);
        p.setAdditive(1, true);
        CHECK_NEAR(p.pose().bones[0].rotation, 125);
        CHECK_NEAR(p.pose().bones[1].x, 4);
    }
    {  // Events do not depend on the frame rate.
        Player p(s);
        p.play(0, "ramp", true);
        CHECK(log(p.update(0)) == "+ramp begin ");
        CHECK(log(p.update(0.9)) == "");
        CHECK(log(p.update(0.1)) == "middle ");
        CHECK(log(p.update(0.5)) == "");
        CHECK(log(p.update(1)) == "end -ramp begin ");
        CHECK_NEAR(p.pose().bones[0].rotation, 105);
        Player big(s);
        big.play(0, "ramp", true);
        CHECK(log(big.update(4.5)) == "+ramp begin middle end -ramp begin middle end -ramp begin ");
        CHECK_NEAR(big.pose().bones[0].rotation, 105);
        Player exact(s);
        exact.play(0, "ramp", true);
        CHECK(log(exact.update(2)) == "+ramp begin middle end -ramp ");
        CHECK(log(exact.update(0.5)) == "begin ");
    }
    {  // Queue: the leftover time goes to the next animation, and the last pose holds.
        Player p(s);
        p.play(0, "ten", false);
        p.queue(0, "ramp", false);
        CHECK(log(p.update(1.5)) == "+ten -ten +ramp begin ");
        CHECK_NEAR(p.pose().bones[0].rotation, 105);
        CHECK(log(p.update(9)) == "middle end -ramp ");
        CHECK(log(p.update(9)) == "");
        CHECK_NEAR(p.pose().bones[0].rotation, 120);
        p.setTimeScale(0.5);
        p.play(0, "ramp", false);
        p.update(1);
        CHECK_NEAR(p.pose().bones[0].rotation, 105);
        CHECK_THROWS(p.play(0, "nope", false));
    }
    {  // Mesh deformation fades like everything else.
        Document d = make();
        d.executeAll(Json::parse(R"([
            {"op":"set_attachment","slot":"s","name":"one","image":"x.png","width":2,"height":2},
            {"op":"set_mesh","slot":"s","name":"one","points":[[0,0],[1,0],[0,1]],"triangles":[[0,1,2]]},
            {"op":"set_deform_key","animation":"ten","slot":"s","attachment":"one","time":0,"offsets":[[4,0],[0,0],[0,2]]}])"));
        Player p(d.skeleton());
        p.play(0, "ramp", true);
        CHECK(p.pose().slots[0].deform.empty());
        p.play(0, "ten", true, 1);
        p.update(0.25);
        CHECK_NEAR(p.pose().slots[0].deform[0].x, 1);
        p.play(1, "ten", true);
        p.setAdditive(1, true);
        CHECK_NEAR(p.pose().slots[0].deform[2].y, 2.5);
    }
    {  // Lint: 'ramp' does not loop, and no skin has the images.
        const auto problems = lint(s, ".");
        int errors = 0, jumps = 0;
        for (const Problem& p : problems) {
            errors += p.error;
            jumps += p.message.find("jumps") != std::string::npos;
        }
        CHECK(errors == 2 && jumps == 1 && problems.size() == 3);
    }
    std::cout << (failures ? "FAILED\n" : "ok\n");
    return failures != 0;
}
