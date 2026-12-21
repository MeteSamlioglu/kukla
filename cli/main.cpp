// Headless access to skeleton files, for scripts and agents.
#include <fstream>
#include <iostream>

#include "document.h"

using namespace kukla;

namespace {

int usage() {
    std::cerr << "usage:\n"
                 "  kukla-cli new   <file>                  create an empty skeleton\n"
                 "  kukla-cli apply <file> <commands|->     apply a JSON array of commands and save\n"
                 "  kukla-cli pose  <file>                  print world positions of all bones\n";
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
    } else if (mode == "pose" && argc == 3) {
        doc.load(argv[2]);
        const auto world = doc.skeleton().worldTransforms();
        Json out = Json::array();
        for (size_t i = 0; i < world.size(); ++i) {
            const Bone& bone = doc.skeleton().bones[i];
            const Vec2 tip = world[i].apply({bone.length, 0});
            out.push_back({{"name", bone.name},
                           {"origin", {world[i].x, world[i].y}},
                           {"tip", {tip.x, tip.y}}});
        }
        std::cout << out.dump(2) << "\n";
    } else {
        return usage();
    }
    return 0;
} catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 1;
}
