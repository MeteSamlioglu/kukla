#pragma once

#include <filesystem>
#include <string>
#include <vector>

struct SDL_Process;

namespace kukla {

// Runs the chat. Each message starts the installed Claude Code CLI in the background with
// the user's own sign-in, so the editor never handles an API key. The only tools it gets
// are those of kukla-mcp, limited to the folder of the open file.
class Agent {
public:
    struct Message {
        enum class Kind { User, Assistant, Tool, Error };
        Kind kind;
        std::string text;
    };

    Agent() = default;
    ~Agent() { stop(); }
    Agent(const Agent&) = delete;
    Agent& operator=(const Agent&) = delete;

    // `context` tells the agent what the user is looking at; it is not shown in the chat.
    // Throws std::runtime_error when the CLI or kukla-mcp cannot be started.
    void send(const std::string& text, const std::string& context, const std::filesystem::path& folder,
              const std::string& model);
    void poll();  // Call once per frame.
    void stop();
    void clear();

    bool busy() const { return process_ != nullptr; }
    const std::vector<Message>& messages() const { return messages_; }

private:
    void handleLine(const std::string& line);
    void finish(int exitCode);

    SDL_Process* process_ = nullptr;
    std::string buffer_;      // Output that does not end in a newline yet.
    std::string otherOutput_; // Output that is not JSON, shown if the CLI fails.
    std::string session_;     // Continues the same conversation.
    bool answered_ = false;   // A final result arrived for the running message.
    std::vector<Message> messages_;
};

}  // namespace kukla
