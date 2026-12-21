#include "agent.h"

#include <SDL3/SDL.h>

#include <cstdlib>
#include <nlohmann/json.hpp>
#include <stdexcept>

namespace kukla {
namespace {

namespace fs = std::filesystem;
using Json = nlohmann::json;

#ifdef _WIN32
constexpr char kPathSeparator = ';';
constexpr const char* kExe = ".exe";
#else
constexpr char kPathSeparator = ':';
constexpr const char* kExe = "";
#endif

constexpr const char* kSystemPrompt =
    "You are the assistant inside Kukla, a 2D skeletal animation editor. You work on the user's skeleton file "
    "through the kukla tools; the editor shows every change at once and the user can undo it. After changing an "
    "animation, lint it and render a strip of frames to check how it looks. Keep replies short and plain, without "
    "Markdown, in the user's language.";

// Apps started from the Finder get a minimal PATH, so add the usual install folders.
std::string searchPath() {
    const char* path = std::getenv("PATH");
    std::string result = path ? path : "";
#ifndef _WIN32
    const char* home = std::getenv("HOME");
    if (home) result += std::string(":") + home + "/.local/bin";
    result += ":/opt/homebrew/bin:/usr/local/bin:/usr/bin:/bin";
#endif
    return result;
}

std::string findCli(const std::string& path) {
    if (const char* chosen = std::getenv("KUKLA_CLAUDE")) return chosen;
    size_t start = 0;
    while (start <= path.size()) {
        const size_t end = std::min(path.find(kPathSeparator, start), path.size());
        const fs::path candidate = fs::path(path.substr(start, end - start)) / (std::string("claude") + kExe);
        std::error_code ec;
        if (end > start && fs::is_regular_file(candidate, ec)) return candidate.string();
        start = end + 1;
    }
    throw std::runtime_error("The chat needs the Claude Code command line tool, which was not found.");
}

std::string findServer() {
    const char* base = SDL_GetBasePath();
    const fs::path folder = base ? base : ".";
    const std::string name = std::string("kukla-mcp") + kExe;
    // Inside a macOS bundle the base path is Contents/Resources, which need not exist, so
    // resolve the ".." without asking the file system.
    for (const fs::path& candidate : {folder / name, (folder / ".." / "MacOS" / name).lexically_normal()}) {
        std::error_code ec;
        if (fs::is_regular_file(candidate, ec)) return fs::weakly_canonical(candidate).string();
    }
    throw std::runtime_error("kukla-mcp is missing next to the editor.");
}

std::string stringOr(const Json& json, const char* key) {
    const auto it = json.find(key);
    return it != json.end() && it->is_string() ? it->get<std::string>() : "";
}

}  // namespace

void Agent::send(const std::string& text, const std::string& context, const fs::path& folder,
                 const std::string& model) {
    if (busy()) return;
    const std::string path = searchPath();
    const Json servers{{"mcpServers", {{"kukla", {{"command", findServer()}, {"args", {folder.string()}}}}}}};
    std::vector<std::string> args{findCli(path), "-p", "--model", model,
                                  "--output-format", "stream-json", "--verbose",
                                  // Nothing but our own tools and prompt: no shell, no file access, no user config.
                                  "--tools", "", "--allowedTools", "mcp__kukla", "--strict-mcp-config",
                                  "--mcp-config", servers.dump(), "--setting-sources", "",
                                  "--system-prompt", kSystemPrompt};
    if (!session_.empty()) args.insert(args.end(), {"--resume", session_});
    std::vector<const char*> argv;
    for (const std::string& a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);

    SDL_Environment* environment = SDL_CreateEnvironment(true);
    SDL_SetEnvironmentVariable(environment, "PATH", path.c_str(), true);
    SDL_UnsetEnvironmentVariable(environment, "CLAUDECODE");  // Set when the editor itself runs under the CLI.
    const SDL_PropertiesID properties = SDL_CreateProperties();
    SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ARGS_POINTER, argv.data());
    SDL_SetPointerProperty(properties, SDL_PROP_PROCESS_CREATE_ENVIRONMENT_POINTER, environment);
    SDL_SetStringProperty(properties, SDL_PROP_PROCESS_CREATE_WORKING_DIRECTORY_STRING, folder.string().c_str());
    SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDIN_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetNumberProperty(properties, SDL_PROP_PROCESS_CREATE_STDOUT_NUMBER, SDL_PROCESS_STDIO_APP);
    SDL_SetBooleanProperty(properties, SDL_PROP_PROCESS_CREATE_STDERR_TO_STDOUT_BOOLEAN, true);
    process_ = SDL_CreateProcessWithProperties(properties);
    SDL_DestroyProperties(properties);
    SDL_DestroyEnvironment(environment);
    if (!process_) throw std::runtime_error(std::string("Cannot start the chat: ") + SDL_GetError());

    // The message goes through standard input, so it can never be read as an option.
    const std::string prompt = "[" + context + "]\n\n" + text;
    SDL_IOStream* input = SDL_GetProcessInput(process_);
    size_t written = 0;
    for (int tries = 0; written < prompt.size() && tries < 200; ++tries) {
        written += SDL_WriteIO(input, prompt.data() + written, prompt.size() - written);
        if (written < prompt.size()) SDL_Delay(1);
    }
    SDL_CloseIO(input);
    buffer_.clear();
    otherOutput_.clear();
    answered_ = false;
    messages_.push_back({Message::Kind::User, text});
}

void Agent::poll() {
    if (!process_) return;
    // Check for the exit first: anything written before it is then read below.
    int exitCode = 0;
    const bool exited = SDL_WaitProcess(process_, false, &exitCode);
    SDL_IOStream* output = SDL_GetProcessOutput(process_);
    char chunk[16384];
    while (const size_t count = SDL_ReadIO(output, chunk, sizeof chunk)) buffer_.append(chunk, count);

    size_t start = 0;
    for (size_t end; (end = buffer_.find('\n', start)) != std::string::npos; start = end + 1)
        handleLine(buffer_.substr(start, end - start));
    buffer_.erase(0, start);
    if (exited) finish(exitCode);
}

void Agent::handleLine(const std::string& line) {
    const Json event = Json::parse(line, nullptr, false);
    if (!event.is_object()) {
        if (otherOutput_.size() < 2000) otherOutput_ += line + "\n";
        return;
    }
    const std::string type = stringOr(event, "type");
    if (const std::string session = stringOr(event, "session_id"); !session.empty()) session_ = session;
    if (type == "assistant" && event.contains("message") && event["message"].is_object()) {
        const Json content = event["message"].value("content", Json::array());
        // Errors arrive as a made-up message and again as the result; show them once, as errors.
        if (!content.is_array() || stringOr(event["message"], "model") == "<synthetic>") return;
        for (const Json& block : content) {
            if (!block.is_object()) continue;
            const std::string kind = stringOr(block, "type");
            if (kind == "text" && !stringOr(block, "text").empty())
                messages_.push_back({Message::Kind::Assistant, stringOr(block, "text")});
            if (kind != "tool_use") continue;
            std::string name = stringOr(block, "name");
            if (name.starts_with("mcp__kukla__")) name = name.substr(12);
            const Json input = block.value("input", Json::object());
            if (input.is_object() && input.contains("commands") && input["commands"].is_array())
                name += " (" + std::to_string(input["commands"].size()) + ")";
            if (input.is_object() && !stringOr(input, "animation").empty()) name += " " + stringOr(input, "animation");
            messages_.push_back({Message::Kind::Tool, name});
        }
    } else if (type == "result") {
        answered_ = true;
        if (event.value("is_error", false)) {
            const std::string text = stringOr(event, "result");
            messages_.push_back({Message::Kind::Error, text.empty() ? "The request failed." : text});
        }
    }
}

void Agent::finish(int exitCode) {
    if (!buffer_.empty()) handleLine(std::exchange(buffer_, {}));
    if (!answered_)
        messages_.push_back({Message::Kind::Error, otherOutput_.empty()
                                                       ? "The chat stopped with code " + std::to_string(exitCode) + "."
                                                       : otherOutput_});
    SDL_DestroyProcess(process_);
    process_ = nullptr;
}

void Agent::stop() {
    if (!process_) return;
    SDL_KillProcess(process_, false);
    SDL_DestroyProcess(process_);
    process_ = nullptr;
    messages_.push_back({Message::Kind::Error, "Stopped."});
}

void Agent::clear() {
    stop();
    messages_.clear();
    session_.clear();
}

}  // namespace kukla
