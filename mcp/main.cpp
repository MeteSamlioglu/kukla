// MCP server over stdio: lets an agent read, edit, check and look at skeleton files.
//
//   kukla-mcp <folder>      only files inside this folder can be used
//
// Supports protocol 2026-07-28 and, for older clients, the versions that start with an
// `initialize` handshake.
#include <SDL3/SDL.h>

#include <algorithm>
#include <fstream>
#include <functional>
#include <iostream>
#include <iterator>

#include "document.h"
#include "editor.h"
#include "lint.h"
#include "platform.h"

using namespace kukla;
namespace fs = std::filesystem;

namespace {

constexpr const char* kModern = "2026-07-28";
constexpr const char* kLegacy[] = {"2025-11-25", "2025-06-18", "2025-03-26", "2024-11-05"};
constexpr const char* kVersionKey = "io.modelcontextprotocol/protocolVersion";

constexpr const char* kInstructions =
    "Kukla skeletons are JSON files with bones, slots, skins and animations. Work in small steps: "
    "read the file, apply commands, lint, then render a strip of frames and look at it. "
    "Positions are Y up and in pixels, angles are counterclockwise degrees, times are seconds. "
    "A person may have the same file open in the editor; it reloads on every change.";

constexpr const char* kCommandHelp = R"(Applies a list of edit commands to a skeleton file. All or nothing. Commands:
create_bone {name, parent?, length?, x?, y?, rotation?, scaleX?, scaleY?, shearX?, shearY?}
set_bone {name, ...same fields except parent}, rename_bone {name, to}, delete_bone {name}
create_ik {name, bone, target, chain? (1 or 2 bones), bendUp?, mix?} turns the bone, and its parent, so the tip reaches the target bone; animate the target. set_ik {name, ...}, delete_ik {name}
create_slot {name, bone, attachment?, blend? (normal|additive|multiply|screen), color? [r,g,b,a]}
set_slot {name, ...same fields}, rename_slot {name, to}, move_slot {name, to (index, 0 = back)}, delete_slot {name}
create_skin {name}, delete_skin {name}
set_attachment {slot, name, skin?, image, width, height, x?, y?, rotation?, scaleX?, scaleY?}, delete_attachment {slot, name, skin?}
grid_mesh {slot, name, skin?, columns, rows}, delete_mesh {slot, name, skin?}
set_mesh {slot, name, skin?, points [[x,y]] in image pixels from its center, triangles [[i,j,k]], weights? [{bone: weight}]}
auto_weights {slot, name, skin?, bones [names]} makes the mesh bend with these bones
create_animation {name, duration?}, rename_animation {name, to}, set_duration {name, duration}, delete_animation {name}
set_key {animation, bone or slot, channel, time, value, curve?}, move_key {..., time, to}, delete_key {..., time}
  bone channels: x y rotation scaleX scaleY shearX shearY; slot channels: red green blue alpha
  values are relative to the setup pose: scale and color are factors, the others are offsets
  curve shapes the way to the next key: "linear", "stepped" or [x1,y1,x2,y2]; [0.4,0,0.6,1] eases in and out
set_attachment_key {animation, slot, time, attachment ("" hides)}, delete_attachment_key {animation, slot, time}
set_deform_key {animation, slot, attachment, time, offsets [[dx,dy]] one per mesh point, curve?}, delete_deform_key {animation, slot, attachment, time}
set_draw_order_key {animation, time, order [every slot, back to front]}, delete_draw_order_key {animation, time}
set_event {animation, time, name, number?, text?}, delete_event {animation, time, name}
Example: {"op":"set_key","animation":"idle","bone":"head","channel":"rotation","time":0.5,"value":5,"curve":[0.4,0,0.6,1]})";

struct ProtocolError : std::runtime_error {
    ProtocolError(int c, const std::string& message, Json d = nullptr)
        : std::runtime_error(message), code(c), data(std::move(d)) {}
    int code;
    Json data;
};

Json text(const std::string& value) { return {{"type", "text"}, {"text", value}}; }

std::string argument(const Json& args, const char* key) {
    if (!args.contains(key) || !args[key].is_string())
        throw std::runtime_error(std::string("'") + key + "' must be a string");
    return args[key].get<std::string>();
}

double number(const Json& args, const char* key, double fallback, double min, double max) {
    if (!args.contains(key)) return fallback;
    if (!args[key].is_number()) throw std::runtime_error(std::string("'") + key + "' must be a number");
    return std::clamp(args[key].get<double>(), min, max);
}

class Server {
public:
    explicit Server(const fs::path& root) : root_(fs::canonical(root)) {}

    // Returns null for notifications, which get no answer.
    Json handle(const Json& request) {
        if (!request.is_object() || !request.contains("method") || !request["method"].is_string())
            return error(nullptr, -32600, "invalid request");
        if (!request.contains("id")) return nullptr;
        const Json id = request["id"];
        try {
            const Json params = request.value("params", Json::object());
            if (!params.is_object()) throw ProtocolError(-32602, "'params' must be an object");
            return {{"jsonrpc", "2.0"}, {"id", id}, {"result", dispatch(request["method"].get<std::string>(), params)}};
        } catch (const ProtocolError& e) {
            return error(id, e.code, e.what(), e.data);
        } catch (const std::exception& e) {
            return error(id, -32603, e.what());
        }
    }

    static Json error(const Json& id, int code, const std::string& message, const Json& data = nullptr) {
        Json e{{"code", code}, {"message", message}};
        if (!data.is_null()) e["data"] = data;
        return {{"jsonrpc", "2.0"}, {"id", id}, {"error", std::move(e)}};
    }

private:
    Json dispatch(const std::string& method, const Json& params) {
        const Json info{{"name", "kukla"}, {"version", "0.1.0"}};
        if (method == "initialize") {
            std::string version = kLegacy[0];
            for (const char* v : kLegacy)
                if (params.contains("protocolVersion") && params["protocolVersion"] == v) version = v;
            return {{"protocolVersion", version}, {"capabilities", {{"tools", Json::object()}}},
                    {"serverInfo", info}, {"instructions", kInstructions}};
        }

        const Json meta = params.value("_meta", Json::object());
        const bool modern = meta.is_object() && meta.contains(kVersionKey);
        if (modern && meta[kVersionKey] != kModern)
            throw ProtocolError(-32022, "Unsupported protocol version",
                                {{"supported", {kModern}}, {"requested", meta[kVersionKey]}});
        Json result;
        if (method == "ping") {
            result = Json::object();
        } else if (method == "server/discover") {
            result = {{"supportedVersions", {kModern}}, {"capabilities", {{"tools", Json::object()}}},
                      {"instructions", kInstructions}, {"ttlMs", 3600000}, {"cacheScope", "public"}};
        } else if (method == "tools/list") {
            result = {{"tools", tools()}, {"ttlMs", 3600000}, {"cacheScope", "public"}};
        } else if (method == "tools/call") {
            result = call(params);
        } else {
            throw ProtocolError(-32601, "unknown method " + method);
        }
        if (modern || method == "server/discover") {
            result["resultType"] = "complete";
            result["_meta"] = {{"io.modelcontextprotocol/serverInfo", info}};
        }
        return result;
    }

    static Json tools() {
        const Json file{{"type", "string"}, {"description", "Path of the skeleton file, relative to the project folder"}};
        const Json animation{{"type", "string"}, {"description", "Animation name; leave out for the setup pose"}};
        const auto tool = [](const char* name, const char* description, Json properties, Json required, bool readOnly) {
            return Json{{"name", name}, {"description", description},
                        {"inputSchema", {{"type", "object"}, {"properties", std::move(properties)}, {"required", std::move(required)}}},
                        {"annotations", {{"readOnlyHint", readOnly}, {"openWorldHint", false}}}};
        };
        const Json only = Json::array({"file"});
        return Json::array({
            tool("create_skeleton", "Creates a new, empty skeleton file. Fails if the file exists.", {{"file", file}}, only, false),
            tool("read_skeleton", "Returns the content of a skeleton file.", {{"file", file}}, only, true),
            tool("apply_commands", kCommandHelp,
                 {{"file", file}, {"commands", {{"type", "array"}, {"items", {{"type", "object"}}}}}},
                 Json::array({"file", "commands"}), false),
            tool("get_pose", "Returns the world position of every bone's origin and tip at a time.",
                 {{"file", file}, {"animation", animation}, {"time", {{"type", "number"}}}}, only, true),
            tool("lint", "Lists likely mistakes: missing images, jumps when looping, very fast turns.", {{"file", file}}, only, true),
            tool("render", "Draws the character as a PNG. With frames > 1, a strip of poses spread evenly over the animation.",
                 {{"file", file}, {"animation", animation}, {"time", {{"type", "number"}, {"description", "Used when frames is 1"}}},
                  {"frames", {{"type", "integer"}, {"minimum", 1}, {"maximum", 16}}},
                  {"height", {{"type", "integer"}, {"minimum", 64}, {"maximum", 1024}, {"description", "Pixels, default 400"}}}},
                 only, true),
        });
    }

    fs::path resolve(const std::string& name) const {
        const fs::path path = fs::weakly_canonical(root_ / name);
        const fs::path relative = path.lexically_relative(root_);
        if (relative.empty() || *relative.begin() == "..") throw std::runtime_error("the path is outside the project folder: " + name);
        return path;
    }

    // A failing tool is a normal result with isError, so that the agent can read why.
    Json call(const Json& params) {
        if (!params.contains("name") || !params["name"].is_string()) throw ProtocolError(-32602, "'name' must be a string");
        const std::string name = params["name"];
        const Json args = params.value("arguments", Json::object());
        if (!args.is_object()) throw ProtocolError(-32602, "'arguments' must be an object");
        const std::map<std::string, std::function<Json()>> handlers{
            {"create_skeleton", [&] { return create(args); }}, {"read_skeleton", [&] { return read(args); }},
            {"apply_commands", [&] { return apply(args); }},   {"get_pose", [&] { return pose(args); }},
            {"lint", [&] { return check(args); }},             {"render", [&] { return render(args); }}};
        const auto handler = handlers.find(name);
        if (handler == handlers.end()) throw ProtocolError(-32602, "unknown tool " + name);
        try {
            return {{"content", Json::array({handler->second()})}, {"isError", false}};
        } catch (const std::exception& e) {
            return {{"content", Json::array({text(e.what())})}, {"isError", true}};
        }
    }

    Json create(const Json& args) const {
        const fs::path path = resolve(argument(args, "file"));
        if (path.extension() != ".json") throw std::runtime_error("the file name must end in .json");
        if (fs::exists(path)) throw std::runtime_error("the file already exists");
        Document().save(path);
        return text("Created.");
    }

    Document load(const Json& args) const {
        Document doc;
        doc.load(resolve(argument(args, "file")));
        return doc;
    }

    Json read(const Json& args) const { return text(toJson(load(args).skeleton()).dump(1)); }

    Json apply(const Json& args) const {
        Document doc = load(args);
        if (!args.contains("commands")) throw std::runtime_error("'commands' is required");
        doc.executeAll(args["commands"]);
        doc.save(doc.path());
        return text("Applied " + std::to_string(args["commands"].size()) + " commands and saved.");
    }

    static const Animation* animationOf(const Document& doc, const Json& args) {
        if (!args.contains("animation")) return nullptr;
        const std::string name = argument(args, "animation");
        const Animation* a = doc.skeleton().findAnimation(name);
        if (!a) throw std::runtime_error("no animation named '" + name + "'");
        return a;
    }

    Json pose(const Json& args) const {
        const Document doc = load(args);
        const Pose p = doc.skeleton().pose(animationOf(doc, args), number(args, "time", 0, 0, 1e6));
        const auto world = worldTransforms(p.bones);
        const auto point = [](Vec2 v) {
            return Json{std::round(v.x * 100) / 100, std::round(v.y * 100) / 100};
        };
        Json out = Json::array();
        for (size_t i = 0; i < world.size(); ++i)
            out.push_back({{"name", p.bones[i].name}, {"origin", point({world[i].x, world[i].y})},
                           {"tip", point(world[i].apply({p.bones[i].length, 0}))}});
        return text(out.dump());
    }

    Json check(const Json& args) const {
        const Document doc = load(args);
        std::string out;
        for (const Problem& p : lint(doc.skeleton(), doc.path().parent_path()))
            out += (p.error ? "error: " : "warning: ") + p.where + ": " + p.message + "\n";
        return text(out.empty() ? "No problems found." : out);
    }

    Json render(const Json& args) const {
        const Document doc = load(args);
        const Animation* animation = animationOf(doc, args);
        for (const Skin& skin : doc.skeleton().skins)
            for (const Skin::Entry& e : skin.entries)
                resolve((doc.path().parent_path() / e.attachment.image).lexically_relative(root_).string());
        const int frames = static_cast<int>(number(args, "frames", 1, 1, 16));
        const int height = static_cast<int>(number(args, "height", 400, 64, 1024));

        Platform platform({.width = std::min(height * 3 / 4 * frames, 4096), .height = height, .hidden = true, .persistLayout = false});
        Editor editor(platform.window());
        editor.open(doc.path());
        if (animation) editor.showAnimation(animation->name, number(args, "time", 0, 0, 1e6));
        for (int i = 0; i < 2; ++i) platform.frame([&] { editor.drawRender(frames); });

        const fs::path file = fs::temp_directory_path() / ("kukla_render_" + std::to_string(SDL_GetPerformanceCounter()) + ".png");
        platform.screenshot(file.string());
        std::ifstream in(file, std::ios::binary);
        const std::string bytes((std::istreambuf_iterator<char>(in)), {});
        in.close();
        fs::remove(file);
        return {{"type", "image"}, {"data", base64(bytes)}, {"mimeType", "image/png"}};
    }

    static std::string base64(const std::string& in) {
        static constexpr char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
        std::string out;
        for (size_t i = 0; i < in.size(); i += 3) {
            unsigned block = 0;
            for (size_t j = 0; j < 3; ++j)
                block = block << 8 | (i + j < in.size() ? static_cast<unsigned char>(in[i + j]) : 0u);
            for (size_t j = 0; j < 4; ++j)
                out += i + j <= in.size() ? table[block >> (18 - 6 * j) & 63] : '=';
        }
        return out;
    }

    fs::path root_;
};

}  // namespace

int main(int argc, char** argv) try {
    if (argc != 2) {
        std::cerr << "usage: kukla-mcp <project folder>\n";
        return 2;
    }
    Server server(argv[1]);
    std::string line;
    while (std::getline(std::cin, line)) {
        if (line.empty()) continue;
        const Json request = Json::parse(line, nullptr, false);
        const Json answer = request.is_discarded() ? Server::error(nullptr, -32700, "parse error") : server.handle(request);
        // Replace invalid UTF-8 rather than fail while answering.
        if (!answer.is_null()) std::cout << answer.dump(-1, ' ', false, Json::error_handler_t::replace) << std::endl;
    }
    return 0;
} catch (const std::exception& e) {
    std::cerr << "error: " << e.what() << "\n";
    return 1;
}
