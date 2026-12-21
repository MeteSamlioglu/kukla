// Headless access to skeleton files, for scripts and agents.
#include <fstream>
#include <iostream>

#include "document.h"
#include "lint.h"

using namespace kukla;

namespace {

int usage() {
    std::cerr << "usage:\n"
                 "  kukla-cli new   <file>                  create an empty skeleton\n"
                 "  kukla-cli apply <file> <commands|->     apply a JSON array of commands and save\n"
                 "  kukla-cli pose  <file> [<animation> <time>]\n"
                 "                                          print world positions of all bones\n"
                 "  kukla-cli lint  <file>                  list likely mistakes; fails if there are errors\n";
    return 2;
}

}  // namespace

int main(int argc, char** argv) try {
    const std::string mode = argc > 1 ? argv[1] : "";
    Document doc;
    if (mode == "new" && argc == 3) {
        if (std::filesystem::exists(argv[2])) throw std::runtime_error("file already exists");
        doc.save(argv[2]);
    } else if (mode == "apply" && argc == 4) {
        doc.load(argv[2]);
        Json commands;
        if (std::string(argv[3]) == "-") {
            commands = Json::parse(std::cin);
        } else {
            std::ifstream in(argv[3]);
            if (!in) throw std::runtime_error(std::string("cannot open ") + argv[3]);
            commands = Json::parse(in);
        }
        doc.executeAll(commands);
        doc.save(argv[2]);
    } else if (mode == "pose" && (argc == 3 || argc == 5)) {
        doc.load(argv[2]);
        const Animation* animation = nullptr;
        double time = 0;
        if (argc == 5) {
            animation = doc.skeleton().findAnimation(argv[3]);
            if (!animation) throw std::runtime_error(std::string("no animation named ") + argv[3]);
            time = std::stod(argv[4]);
        }
        const auto world = worldTransforms(doc.skeleton().pose(animation, time).bones);
        Json out = Json::array();
        for (size_t i = 0; i < world.size(); ++i) {
            const Bone& bone = doc.skeleton().bones[i];
            const Vec2 tip = world[i].apply({bone.length, 0});
            out.push_back({{"name", bone.name},
                           {"origin", {world[i].x, world[i].y}},
                           {"tip", {tip.x, tip.y}}});
        }
        std::cout << out.dump(2) << "\n";
    } else if (mode == "lint" && argc == 3) {
        doc.load(argv[2]);
        bool failed = false;
        for (const Problem& p : lint(doc.skeleton(), std::filesystem::path(argv[2]).parent_path())) {
            std::cout << (p.error ? "error: " : "warning: ") << p.where << ": " << p.message << "\n";
            failed = failed || p.error;
        }
        return failed;
    } else {
        return usage();
    }
    return 0;
} catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 1;
}
