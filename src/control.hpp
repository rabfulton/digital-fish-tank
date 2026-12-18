#pragma once
#include "json_lite.hpp"
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace tank {

enum class SoundTheme;
struct SoundControl {
    bool enabled;
    float volume;
    SoundTheme theme;
    JsonValue json() const;
    // Apply all fields together only after the entire request validates.
    bool update(const JsonValue &params, std::string &error);
};
bool parseBoolOrToggle(const JsonValue *value, bool current, bool &out);

struct ControlRequest {
    int client = -1;
    JsonValue id;
    std::string cmd;
    JsonValue params; // Full parsed JSON request object.
};

enum class ControlClientStatus {
    Ok = 0,
    CommandError = 1,
    ConnectError = 2,
    Timeout = 3,
};

struct ControlClientReply {
    ControlClientStatus status = ControlClientStatus::ConnectError;
    JsonValue response;
    std::string error;
};

// Endpoint & protocol helpers (OS-independent except defaultControlDirectory).
bool validInstanceName(std::string_view name);
std::filesystem::path defaultControlDirectory();
std::filesystem::path defaultControlSocketPath(const std::string &instance = {});
std::filesystem::path resolveClientSocketPath(const std::string &explicitSocket, const std::string &instance);

bool parseControlLine(std::string_view line, ControlRequest &out, std::string &error);
std::string formatControlReply(const JsonValue &id, const JsonValue &result);
std::string formatControlError(const JsonValue &id, std::string_view code, std::string_view message);
std::string formatControlEvent(std::string_view topic, const JsonValue &fields);

// Non-blocking, main-thread polled control server.
// Transport is isolated in the Impl (AF_UNIX on POSIX; ready for AF_UNIX/Named Pipes on Windows).
class ControlServer {
  public:
    static constexpr size_t maxLineBytes = 16384;
    static constexpr size_t maxClients = 16;
    static constexpr size_t maxOutBytes = 262144;

    ControlServer();
    ~ControlServer();
    ControlServer(const ControlServer &) = delete;
    ControlServer &operator=(const ControlServer &) = delete;

    bool start(const std::filesystem::path &socketPath, std::string &error);
    void poll(std::vector<ControlRequest> &out);
    void reply(int client, const JsonValue &id, const JsonValue &result);
    void fail(int client, const JsonValue &id, std::string_view code, std::string_view message);
    void subscribe(int client, const std::vector<std::string> &topics);
    void broadcast(std::string_view topic, const JsonValue &fields);
    void flush();
    void stop();

    bool running() const;
    const std::filesystem::path &socketPath() const;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

// Blocking single-request and streaming client helpers (used by `ctl` and tests).
ControlClientReply controlSendRequest(const std::filesystem::path &socketPath, const JsonValue &request,
                                      int timeoutMs = 2000);
ControlClientStatus controlWatchEvents(const std::filesystem::path &socketPath,
                                       const std::vector<std::string> &topics,
                                       const std::function<bool(std::string_view)> &onEventLine,
                                       std::string &error, int connectTimeoutMs = 2000);

// Handles `digital-fish-tank ctl ...` before SDL/Vulkan initialization.
int runControlCli(int argc, char **argv);

} // namespace tank
