#include "control.hpp"
#include "audio.hpp"
#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cmath>
#include <csignal>
#include <cstdlib>
#include <cstring>
#include <iomanip>
#include <iostream>
#include <sstream>

#if !defined(_WIN32)
#include <fcntl.h>
#include <poll.h>
#include <sys/file.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <unistd.h>
#endif

namespace tank {
namespace {

using SteadyClock = std::chrono::steady_clock;

std::string trimLine(std::string_view s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n'))
        s.remove_suffix(1);
    return std::string(s);
}

struct RateBucket {
    double tokens = 40.0;
    double rate = 20.0;
    double burst = 40.0;
    SteadyClock::time_point last = SteadyClock::now();

    RateBucket(double r, double b) : tokens(b), rate(r), burst(b) {}

    bool take(SteadyClock::time_point now) {
        double dt = std::chrono::duration<double>(now - last).count();
        if (dt > 0.0) {
            tokens = std::min(burst, tokens + dt * rate);
            last = now;
        }
        if (tokens < 1.0)
            return false;
        tokens -= 1.0;
        return true;
    }
};

#if !defined(_WIN32)
std::string errnoMessage(const std::string &prefix) {
    return prefix + ": " + std::strerror(errno);
}

bool createPrivateDir(const std::filesystem::path &dir, std::string &error) {
    std::error_code ec;
    if (!std::filesystem::exists(dir, ec)) {
        if (!std::filesystem::create_directories(dir, ec) && ec) {
            error = "Cannot create control directory " + dir.string() + ": " + ec.message();
            return false;
        }
    }
    if (::chmod(dir.c_str(), 0700) != 0) {
        error = errnoMessage("Cannot secure control directory " + dir.string());
        return false;
    }
    return true;
}

bool setNonBlocking(int fd) {
    int flags = ::fcntl(fd, F_GETFL, 0);
    if (flags < 0)
        return false;
    return ::fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

int connectUnixSocket(const std::filesystem::path &socketPath, int timeoutMs, std::string &error,
                      bool &timedOut) {
    timedOut = false;
    std::string pathStr = socketPath.string();
    sockaddr_un addr{};
    if (pathStr.size() >= sizeof(addr.sun_path)) {
        error = "Control socket path is too long: " + pathStr;
        return -1;
    }
    int fd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        error = errnoMessage("Cannot create Unix socket");
        return -1;
    }
    addr.sun_family = AF_UNIX;
    std::memcpy(addr.sun_path, pathStr.c_str(), pathStr.size() + 1);
    if (::connect(fd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) == 0)
        return fd;
    if (errno != EINPROGRESS && errno != EAGAIN) {
        error = errnoMessage("Cannot connect to " + pathStr);
        ::close(fd);
        return -1;
    }
    pollfd pfd{fd, POLLOUT, 0};
    int ready = ::poll(&pfd, 1, timeoutMs);
    if (ready == 0) {
        timedOut = true;
        error = "Timed out connecting to " + pathStr;
        ::close(fd);
        return -1;
    }
    if (ready < 0) {
        error = errnoMessage("Poll failed while connecting to " + pathStr);
        ::close(fd);
        return -1;
    }
    int soErr = 0;
    socklen_t len = sizeof(soErr);
    if (::getsockopt(fd, SOL_SOCKET, SO_ERROR, &soErr, &len) != 0 || soErr != 0) {
        errno = soErr ? soErr : errno;
        error = errnoMessage("Cannot connect to " + pathStr);
        ::close(fd);
        return -1;
    }
    return fd;
}

bool writeAllTimeout(int fd, std::string_view data, SteadyClock::time_point deadline, std::string &error,
                     bool &timedOut) {
    size_t written = 0;
    while (written < data.size()) {
        int remaining = int(std::chrono::duration_cast<std::chrono::milliseconds>(
                                deadline - SteadyClock::now())
                                .count());
        if (remaining <= 0) {
            timedOut = true;
            error = "Timed out sending control request";
            return false;
        }
        pollfd pfd{fd, POLLOUT, 0};
        int ready = ::poll(&pfd, 1, remaining);
        if (ready == 0) {
            timedOut = true;
            error = "Timed out sending control request";
            return false;
        }
        if (ready < 0) {
            if (errno == EINTR)
                continue;
            error = errnoMessage("Write poll failed");
            return false;
        }
        ssize_t n = ::send(fd, data.data() + written, data.size() - written, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;
            error = errnoMessage("Write failed");
            return false;
        }
        written += size_t(n);
    }
    return true;
}

bool readLineTimeout(int fd, std::string &buffer, std::string &line, SteadyClock::time_point deadline,
                     std::string &error, bool &timedOut, bool &eof) {
    eof = false;
    while (true) {
        size_t nl = buffer.find('\n');
        if (nl != std::string::npos) {
            line = trimLine(std::string_view(buffer).substr(0, nl));
            buffer.erase(0, nl + 1);
            return true;
        }
        if (buffer.size() > ControlServer::maxLineBytes) {
            error = "Reply exceeded maximum line length";
            return false;
        }
        int remaining = int(std::chrono::duration_cast<std::chrono::milliseconds>(
                                deadline - SteadyClock::now())
                                .count());
        if (remaining <= 0) {
            timedOut = true;
            error = "Timed out waiting for control reply";
            return false;
        }
        pollfd pfd{fd, POLLIN, 0};
        int ready = ::poll(&pfd, 1, remaining);
        if (ready == 0) {
            timedOut = true;
            error = "Timed out waiting for control reply";
            return false;
        }
        if (ready < 0) {
            if (errno == EINTR)
                continue;
            error = errnoMessage("Read poll failed");
            return false;
        }
        char chunk[2048];
        ssize_t n = ::recv(fd, chunk, sizeof(chunk), 0);
        if (n == 0) {
            eof = true;
            error = "Control connection closed before reply";
            return false;
        }
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;
            error = errnoMessage("Read failed");
            return false;
        }
        buffer.append(chunk, size_t(n));
    }
}
#endif

static volatile std::sig_atomic_t watchStopped = 0;
static void handleWatchSignal(int) {
    watchStopped = 1;
}

void printCliUsage() {
    std::cout << R"(Digital Fish Tank - remote control client

Usage: digital-fish-tank ctl [options] <command> [args...]

Options:
  --instance NAME      Target a named instance (control-NAME.sock)
  --socket PATH        Connect to an explicit socket path
  --json               Print the raw JSON result
  --no-persist         Do not update saved session preferences
  --timeout MS         Connection/reply timeout in milliseconds (default 2000)
  --help               Show this guide

Commands:
  status                                  Show current tank state
  hello                                   Show server version and capabilities
  voyage shot <name> [cut]                Change the Open Voyage shot
  voyage cinematic on|off|toggle          Automatic shots or locked chase
  biome list                              List available biomes
  biome next | prev                       Step to next or previous biome
  biome set <key|index|random>            Switch biome
  palette list                            List colour palettes
  palette next | prev | set <key|index>   Switch colour palette
  tank list                               List saved tanks
  tank load <id|name>                     Load a saved tank
  pause | resume | toggle                 Control simulation playback
  speed <0.25-4|faster|slower>            Set simulation speed
  reseed [seed]                           Reseed habitat
  view <habitat|density|regulation>       Switch view mode
  currents <on|off|toggle>                Show/hide current vectors
  ui <on|off|toggle>                      Show/hide instruments HUD
  sound <on|off|toggle>                   Mute/unmute master audio
  sound theme <acoustic|synthesizer|sakura> Switch soundscape
  sound volume <0-1>                      Set master audio volume
  volume <0-1>                            Shorthand for sound volume
  feed [x y]                              Release nutrients (normalised 0..1)
  tap [x y]                               Tap glass (normalised 0..1)
  notify <message...>                     Display an on-screen notice
  watch [topic...]                        Stream live JSON state events
  raw '<json>'                            Send a raw JSON request object
  quit                                    Request graceful exit (requires --control-allow-quit)
)";
}

bool parseDoubleStrict(const std::string &s, double &out) {
    if (s.empty())
        return false;
    char *end = nullptr;
    errno = 0;
    double v = std::strtod(s.c_str(), &end);
    if (errno != 0 || !end || *end != '\0' || !std::isfinite(v))
        return false;
    out = v;
    return true;
}

bool parseBoolWord(const std::string &s, JsonValue &out) {
    if (s == "on" || s == "true" || s == "1" || s == "yes") {
        out = JsonValue(true);
        return true;
    }
    if (s == "off" || s == "false" || s == "0" || s == "no") {
        out = JsonValue(false);
        return true;
    }
    if (s == "toggle") {
        out = JsonValue("toggle");
        return true;
    }
    return false;
}

void printHumanResult(const std::string &cmd, const JsonValue &result) {
    if (cmd == "status" && result.isObject()) {
        if (const auto *b = result.find("biome"); b && b->isObject())
            std::cout << "Biome:   " << b->find("name")->asString() << " (" << b->find("key")->asString()
                      << ")\n";
        if (const auto *p = result.find("palette"); p && p->isObject())
            std::cout << "Palette: " << p->find("name")->asString() << " (" << p->find("key")->asString()
                      << ")\n";
        if (const auto *t = result.find("tank"); t && t->isObject())
            std::cout << "Tank:    " << t->find("name")->asString() << " (" << t->find("id")->asString()
                      << ")\n";
        if (const auto *s = result.find("sound"); s && s->isObject()) {
            bool on = s->find("enabled") && s->find("enabled")->asBool();
            double vol = s->find("volume") ? s->find("volume")->asNumber() : 0.0;
            std::cout << "Sound:   " << (on ? "on" : "off") << " (" << int(std::round(vol * 100.0)) << "%)";
            if (const auto *theme = s->find("theme"); theme && theme->isString())
                std::cout << " " << theme->asString();
            std::cout << "\n";
        }
        std::cout << "State:   " << (result.find("paused") && result.find("paused")->asBool() ? "paused" : "running")
                  << ", speed " << (result.find("speed") ? result.find("speed")->asNumber() : 1.0) << "x"
                  << ", view " << (result.find("view") ? result.find("view")->asString() : "habitat")
                  << ", UI " << (result.find("uiVisible") && result.find("uiVisible")->asBool() ? "on" : "off")
                  << "\n";
        if (const auto *mode = result.find("mode")) {
            std::cout << "Mode:    " << mode->asString();
            if (const auto *fps = result.find("fps"))
                std::cout << " (" << std::fixed << std::setprecision(1) << fps->asNumber() << " FPS)";
            std::cout << "\n";
        }
        return;
    }
    if (cmd == "biome.list" && result.isArray()) {
        for (const auto &item : result.asArray()) {
            if (!item.isObject())
                continue;
            int idx = item.find("index") ? int(item.find("index")->asNumber()) : 0;
            std::cout << idx << "  " << (item.find("key") ? item.find("key")->asString() : "") << "  "
                      << (item.find("name") ? item.find("name")->asString() : "") << "\n";
        }
        return;
    }
    if (cmd == "palette.list" && result.isArray()) {
        for (const auto &item : result.asArray()) {
            if (!item.isObject())
                continue;
            int idx = item.find("index") ? int(item.find("index")->asNumber()) : 0;
            std::cout << idx << "  " << (item.find("key") ? item.find("key")->asString() : "") << "  "
                      << (item.find("name") ? item.find("name")->asString() : "") << "\n";
        }
        return;
    }
    if (cmd == "tank.list" && result.isArray()) {
        for (const auto &item : result.asArray()) {
            if (!item.isObject())
                continue;
            std::cout << (item.find("id") ? item.find("id")->asString() : "") << "  "
                      << (item.find("name") ? item.find("name")->asString() : "") << "\n";
        }
        return;
    }
    std::cout << serializeJson(result) << "\n";
}

} // namespace

bool parseBoolOrToggle(const JsonValue *value, bool current, bool &out) {
    if (value && value->isBool()) {
        out = value->asBool();
        return true;
    }
    if (value && value->asString() == "toggle") {
        out = !current;
        return true;
    }
    return false;
}

JsonValue SoundControl::json() const {
    return JsonValue::object(
        {{"enabled", enabled}, {"volume", double(volume)}, {"theme", soundThemes[size_t(theme)].key}});
}

bool SoundControl::update(const JsonValue &params, std::string &error) {
    const auto *en = params.find("enabled");
    const auto *vol = params.find("volume");
    const auto *bank = params.find("theme");
    auto nextTheme = bank ? parseSoundTheme(bank->asString()) : std::optional{theme};
    bool next = enabled;
    if (!en && !vol && !bank)
        error = "provide 'enabled', 'volume' or 'theme'";
    else if (en && !parseBoolOrToggle(en, enabled, next))
        error = "'enabled' must be boolean or 'toggle'";
    else if (vol && (!vol->isNumber() || !std::isfinite(vol->asNumber()) || vol->asNumber() < 0.0 ||
                     vol->asNumber() > 1.0))
        error = "'volume' must be in [0, 1]";
    else if (!nextTheme)
        error = "'theme' must be 'acoustic', 'synthesizer', or 'sakura'";
    else {
        enabled = next;
        if (vol)
            volume = float(vol->asNumber());
        theme = *nextTheme;
        return true;
    }
    return false;
}

bool validInstanceName(std::string_view name) {
    if (name.empty() || name.size() > 48)
        return false;
    for (unsigned char c : name) {
        if (!(std::isalnum(c) || c == '-' || c == '_'))
            return false;
    }
    return true;
}

std::filesystem::path defaultControlDirectory() {
#if defined(_WIN32)
    if (const char *localAppData = std::getenv("LOCALAPPDATA"); localAppData && *localAppData)
        return std::filesystem::path(localAppData) / "digital-fish-tank";
    return std::filesystem::temp_directory_path() / "digital-fish-tank";
#else
    if (const char *xdg = std::getenv("XDG_RUNTIME_DIR"); xdg && xdg[0] == '/')
        return std::filesystem::path(xdg) / "digital-fish-tank";
    return std::filesystem::path("/tmp") / ("digital-fish-tank-" + std::to_string(unsigned(::getuid())));
#endif
}

std::filesystem::path defaultControlSocketPath(const std::string &instance) {
    std::string filename = instance.empty() ? "control.sock" : ("control-" + instance + ".sock");
    return defaultControlDirectory() / filename;
}

std::filesystem::path resolveClientSocketPath(const std::string &explicitSocket, const std::string &instance) {
    if (!explicitSocket.empty())
        return std::filesystem::path(explicitSocket);
    if (!instance.empty())
        return defaultControlSocketPath(instance);
    auto primary = defaultControlSocketPath();
    std::error_code ec;
    if (std::filesystem::exists(primary, ec))
        return primary;
    auto dir = defaultControlDirectory();
    if (std::filesystem::is_directory(dir, ec)) {
        std::vector<std::filesystem::path> found;
        for (const auto &entry : std::filesystem::directory_iterator(dir, ec)) {
            auto name = entry.path().filename().string();
            if (name.rfind("control-", 0) == 0 && name.size() > 13 &&
                name.compare(name.size() - 5, 5, ".sock") == 0) {
                found.push_back(entry.path());
            }
        }
        if (found.size() == 1)
            return found.front();
    }
    return primary;
}

bool parseControlLine(std::string_view line, ControlRequest &out, std::string &error) {
    out = {};
    JsonValue parsed;
    if (!parseJson(line, parsed, error, 8))
        return false;
    if (!parsed.isObject()) {
        error = "request must be a JSON object";
        return false;
    }
    const JsonValue *cmdVal = parsed.find("cmd");
    if (!cmdVal || !cmdVal->isString() || cmdVal->asString().empty()) {
        error = "request requires a non-empty string 'cmd'";
        return false;
    }
    if (const JsonValue *idVal = parsed.find("id")) {
        if (!idVal->isNull() && !idVal->isString() && !idVal->isNumber()) {
            error = "'id' must be a string, number, or null";
            return false;
        }
        out.id = *idVal;
    }
    out.cmd = cmdVal->asString();
    out.params = std::move(parsed);
    return true;
}

std::string formatControlReply(const JsonValue &id, const JsonValue &result) {
    JsonValue obj = JsonValue::object();
    if (!id.isNull())
        obj.set("id", id);
    obj.set("ok", true);
    obj.set("result", result);
    return serializeJson(obj) + "\n";
}

std::string formatControlError(const JsonValue &id, std::string_view code, std::string_view message) {
    JsonValue obj = JsonValue::object();
    if (!id.isNull())
        obj.set("id", id);
    obj.set("ok", false);
    obj.set("error", JsonValue::object({{"code", std::string(code)}, {"message", std::string(message)}}));
    return serializeJson(obj) + "\n";
}

std::string formatControlEvent(std::string_view topic, const JsonValue &fields) {
    JsonValue obj = JsonValue::object({{"event", std::string(topic)}});
    if (fields.isObject()) {
        for (const auto &kv : fields.asObject())
            if (kv.first != "event")
                obj.set(kv.first, kv.second);
    } else if (!fields.isNull()) {
        obj.set("data", fields);
    }
    return serializeJson(obj) + "\n";
}

struct ControlServer::Impl {
    std::filesystem::path path;
    std::filesystem::path lockPath;
    int listenFd = -1;
    int lockFd = -1;
    int nextClientId = 1;

    struct Client {
        int id = 0;
        int fd = -1;
        std::string in;
        std::string out;
        bool subscribed = false;
        std::vector<std::string> topics; // empty = all topics
        bool closing = false;
        RateBucket cmdBucket{20.0, 40.0};
        RateBucket interactBucket{5.0, 10.0};
    };
    std::vector<Client> clients;

    Client *findClient(int id) {
        for (auto &c : clients)
            if (c.id == id)
                return &c;
        return nullptr;
    }

    void queueWrite(Client &c, const std::string &payload) {
        if (c.closing)
            return;
        if (c.out.size() + payload.size() > maxOutBytes) {
            c.closing = true;
            return;
        }
        c.out += payload;
    }

#if !defined(_WIN32)
    void flushClient(Client &c) {
        while (!c.out.empty() && !c.closing) {
            ssize_t n = ::send(c.fd, c.out.data(), c.out.size(), MSG_NOSIGNAL);
            if (n > 0) {
                c.out.erase(0, size_t(n));
            } else if (n < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                break;
            } else if (n < 0 && errno == EINTR) {
                continue;
            } else {
                c.closing = true;
                break;
            }
        }
    }

    void reapClosed() {
        clients.erase(std::remove_if(clients.begin(), clients.end(),
                                     [](Client &c) {
                                         if (!c.closing)
                                             return false;
                                         if (c.fd >= 0)
                                             ::close(c.fd);
                                         return true;
                                     }),
                      clients.end());
    }
#endif

    bool start(const std::filesystem::path &socketPath, std::string &error) {
        stop();
#if defined(_WIN32)
        (void)socketPath;
        error = "Control server transport is not yet implemented on Windows";
        return false;
#else
        if (socketPath.empty()) {
            error = "Control socket path must not be empty";
            return false;
        }
        std::string pathStr = socketPath.string();
        sockaddr_un addr{};
        if (pathStr.size() >= sizeof(addr.sun_path)) {
            error = "Control socket path exceeds Unix socket limit: " + pathStr;
            return false;
        }
        auto dir = socketPath.parent_path();
        if (!dir.empty() && !createPrivateDir(dir, error))
            return false;

        lockPath = socketPath;
        lockPath += ".lock";
        lockFd = ::open(lockPath.c_str(), O_CREAT | O_RDWR | O_CLOEXEC, 0600);
        if (lockFd < 0) {
            error = errnoMessage("Cannot open control lock file " + lockPath.string());
            lockPath.clear();
            return false;
        }
        if (::flock(lockFd, LOCK_EX | LOCK_NB) != 0) {
            if (errno == EWOULDBLOCK || errno == EAGAIN)
                error = "control socket in use (" + pathStr + "); pass --instance NAME";
            else
                error = errnoMessage("Cannot lock control socket");
            ::close(lockFd);
            lockFd = -1;
            lockPath.clear();
            return false;
        }
        ::unlink(pathStr.c_str());

        listenFd = ::socket(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC, 0);
        if (listenFd < 0) {
            error = errnoMessage("Cannot create control socket");
            stop();
            return false;
        }
        addr.sun_family = AF_UNIX;
        std::memcpy(addr.sun_path, pathStr.c_str(), pathStr.size() + 1);
        if (::bind(listenFd, reinterpret_cast<sockaddr *>(&addr), sizeof(addr)) != 0) {
            error = errnoMessage("Cannot bind control socket " + pathStr);
            stop();
            return false;
        }
        ::chmod(pathStr.c_str(), 0600);
        if (::listen(listenFd, 8) != 0) {
            error = errnoMessage("Cannot listen on control socket " + pathStr);
            stop();
            return false;
        }
        path = socketPath;
        return true;
#endif
    }

    void poll(std::vector<ControlRequest> &out) {
#if defined(_WIN32)
        (void)out;
#else
        if (listenFd < 0)
            return;

        std::vector<pollfd> pfds;
        pfds.reserve(clients.size() + 1);
        pfds.push_back({listenFd, POLLIN, 0});
        for (const auto &c : clients) {
            short events = POLLIN;
            if (!c.out.empty())
                events |= POLLOUT;
            pfds.push_back({c.fd, events, 0});
        }
        int ready = ::poll(pfds.data(), nfds_t(pfds.size()), 0);
        if (ready <= 0)
            return;

        // Accept new connections.
        if (pfds[0].revents & POLLIN) {
            while (true) {
                int fd = ::accept(listenFd, nullptr, nullptr);
                if (fd < 0) {
                    if (errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR)
                        break;
                    break;
                }
                ::fcntl(fd, F_SETFD, FD_CLOEXEC);
                if (!setNonBlocking(fd)) {
                    ::close(fd);
                    continue;
                }
#if defined(__linux__) && defined(SO_PEERCRED)
                ucred cred{};
                socklen_t credLen = sizeof(cred);
                if (::getsockopt(fd, SOL_SOCKET, SO_PEERCRED, &cred, &credLen) != 0 ||
                    cred.uid != ::getuid()) {
                    ::close(fd);
                    continue;
                }
#endif
                if (clients.size() >= maxClients) {
                    std::string err = formatControlError(nullptr, "busy", "too many control clients");
                    (void)::send(fd, err.data(), err.size(), MSG_NOSIGNAL);
                    ::close(fd);
                    continue;
                }
                Client client;
                client.id = nextClientId++;
                client.fd = fd;
                clients.push_back(std::move(client));
            }
        }

        auto now = SteadyClock::now();
        size_t existingCount = pfds.size() - 1;
        for (size_t i = 0; i < existingCount; i++) {
            short revents = pfds[i + 1].revents;
            auto &c = clients[i];
            if (revents & (POLLERR | POLLNVAL)) {
                c.closing = true;
                continue;
            }
            if (revents & POLLOUT)
                flushClient(c);
            if ((revents & (POLLIN | POLLHUP)) && !c.closing) {
                char buf[2048];
                while (true) {
                    ssize_t n = ::recv(c.fd, buf, sizeof(buf), 0);
                    if (n > 0) {
                        if (c.in.size() + size_t(n) > maxLineBytes * 2) {
                            queueWrite(c, formatControlError(nullptr, "bad_request",
                                                             "request exceeds maximum line length"));
                            flushClient(c);
                            c.closing = true;
                            break;
                        }
                        c.in.append(buf, size_t(n));
                    } else if (n == 0) {
                        c.closing = true;
                        break;
                    } else {
                        if (errno == EAGAIN || errno == EWOULDBLOCK)
                            break;
                        if (errno == EINTR)
                            continue;
                        c.closing = true;
                        break;
                    }
                }
                while (!c.closing) {
                    size_t nl = c.in.find('\n');
                    if (nl == std::string::npos) {
                        if (c.in.size() > maxLineBytes) {
                            queueWrite(c, formatControlError(nullptr, "bad_request",
                                                             "request exceeds maximum line length"));
                            flushClient(c);
                            c.closing = true;
                        }
                        break;
                    }
                    if (nl > maxLineBytes) {
                        queueWrite(c, formatControlError(nullptr, "bad_request",
                                                         "request exceeds maximum line length"));
                        flushClient(c);
                        c.closing = true;
                        break;
                    }
                    std::string line = trimLine(std::string_view(c.in).substr(0, nl));
                    c.in.erase(0, nl + 1);
                    if (line.empty())
                        continue;

                    ControlRequest req;
                    std::string parseErr;
                    if (!parseControlLine(line, req, parseErr)) {
                        queueWrite(c, formatControlError(nullptr, "bad_request", parseErr));
                        continue;
                    }
                    if (!c.cmdBucket.take(now) ||
                        ((req.cmd == "feed" || req.cmd == "tap") && !c.interactBucket.take(now))) {
                        queueWrite(c, formatControlError(req.id, "busy", "rate limit exceeded"));
                        continue;
                    }
                    req.client = c.id;
                    out.push_back(std::move(req));
                }
                flushClient(c);
            }
        }
        reapClosed();
#endif
    }

    void flush() {
#if !defined(_WIN32)
        for (auto &c : clients)
            flushClient(c);
        reapClosed();
#endif
    }

    void stop() {
#if !defined(_WIN32)
        if (listenFd >= 0) {
            std::string bye = formatControlEvent("bye", JsonValue::object());
            for (auto &c : clients) {
                if (c.subscribed && !c.closing)
                    queueWrite(c, bye);
                flushClient(c);
                if (c.fd >= 0)
                    ::close(c.fd);
            }
            clients.clear();
            ::close(listenFd);
            listenFd = -1;
        }
        if (!path.empty()) {
            ::unlink(path.c_str());
            path.clear();
        }
        if (lockFd >= 0) {
            ::flock(lockFd, LOCK_UN);
            ::close(lockFd);
            lockFd = -1;
        }
        if (!lockPath.empty()) {
            ::unlink(lockPath.c_str());
            lockPath.clear();
        }
#endif
    }

    ~Impl() { stop(); }
};

ControlServer::ControlServer() : impl(std::make_unique<Impl>()) {}
ControlServer::~ControlServer() = default;

bool ControlServer::start(const std::filesystem::path &socketPath, std::string &error) {
    return impl->start(socketPath, error);
}

void ControlServer::poll(std::vector<ControlRequest> &out) {
    impl->poll(out);
}

void ControlServer::reply(int client, const JsonValue &id, const JsonValue &result) {
    if (auto *c = impl->findClient(client))
        impl->queueWrite(*c, formatControlReply(id, result));
}

void ControlServer::fail(int client, const JsonValue &id, std::string_view code, std::string_view message) {
    if (auto *c = impl->findClient(client))
        impl->queueWrite(*c, formatControlError(id, code, message));
}

void ControlServer::subscribe(int client, const std::vector<std::string> &topics) {
    if (auto *c = impl->findClient(client)) {
        c->subscribed = true;
        c->topics = topics;
    }
}

void ControlServer::broadcast(std::string_view topic, const JsonValue &fields) {
    if (impl->clients.empty())
        return;
    std::string line;
    for (auto &c : impl->clients) {
        if (!c.subscribed || c.closing)
            continue;
        if (!c.topics.empty() &&
            std::find(c.topics.begin(), c.topics.end(), topic) == c.topics.end())
            continue;
        if (line.empty())
            line = formatControlEvent(topic, fields);
        impl->queueWrite(c, line);
    }
}

void ControlServer::flush() {
    impl->flush();
}

void ControlServer::stop() {
    impl->stop();
}

bool ControlServer::running() const {
    return impl->listenFd >= 0;
}

const std::filesystem::path &ControlServer::socketPath() const {
    return impl->path;
}

ControlClientReply controlSendRequest(const std::filesystem::path &socketPath, const JsonValue &request,
                                      int timeoutMs) {
    ControlClientReply result;
#if defined(_WIN32)
    (void)socketPath;
    (void)request;
    (void)timeoutMs;
    result.status = ControlClientStatus::ConnectError;
    result.error = "Control client transport is not yet implemented on Windows";
    return result;
#else
    auto deadline = SteadyClock::now() + std::chrono::milliseconds(std::max(50, timeoutMs));
    bool timedOut = false;
    int fd = connectUnixSocket(socketPath, std::max(50, timeoutMs), result.error, timedOut);
    if (fd < 0) {
        result.status = timedOut ? ControlClientStatus::Timeout : ControlClientStatus::ConnectError;
        return result;
    }
    struct FdGuard {
        int fd;
        ~FdGuard() {
            if (fd >= 0)
                ::close(fd);
        }
    } guard{fd};

    std::string payload = serializeJson(request) + "\n";
    if (!writeAllTimeout(fd, payload, deadline, result.error, timedOut)) {
        result.status = timedOut ? ControlClientStatus::Timeout : ControlClientStatus::ConnectError;
        return result;
    }
    std::string buffer, line;
    bool eof = false;
    if (!readLineTimeout(fd, buffer, line, deadline, result.error, timedOut, eof)) {
        result.status = timedOut ? ControlClientStatus::Timeout : ControlClientStatus::ConnectError;
        return result;
    }
    std::string parseErr;
    if (!parseJson(line, result.response, parseErr, 12) || !result.response.isObject()) {
        result.status = ControlClientStatus::CommandError;
        result.error = "Invalid JSON reply from server: " + parseErr;
        return result;
    }
    const JsonValue *ok = result.response.find("ok");
    if (ok && ok->isBool() && ok->asBool()) {
        result.status = ControlClientStatus::Ok;
        return result;
    }
    result.status = ControlClientStatus::CommandError;
    if (const JsonValue *err = result.response.find("error"); err && err->isObject()) {
        const JsonValue *msg = err->find("message");
        result.error = msg && msg->isString() ? msg->asString() : "Command failed";
    } else {
        result.error = "Command failed";
    }
    return result;
#endif
}

ControlClientStatus controlWatchEvents(const std::filesystem::path &socketPath,
                                       const std::vector<std::string> &topics,
                                       const std::function<bool(std::string_view)> &onEventLine,
                                       std::string &error, int connectTimeoutMs) {
#if defined(_WIN32)
    (void)socketPath;
    (void)topics;
    (void)onEventLine;
    (void)connectTimeoutMs;
    error = "Control client transport is not yet implemented on Windows";
    return ControlClientStatus::ConnectError;
#else
    auto deadline = SteadyClock::now() + std::chrono::milliseconds(std::max(50, connectTimeoutMs));
    bool timedOut = false;
    int fd = connectUnixSocket(socketPath, std::max(50, connectTimeoutMs), error, timedOut);
    if (fd < 0)
        return timedOut ? ControlClientStatus::Timeout : ControlClientStatus::ConnectError;
    struct FdGuard {
        int fd;
        ~FdGuard() {
            if (fd >= 0)
                ::close(fd);
        }
    } guard{fd};

    JsonValue req = JsonValue::object({{"id", 1}, {"cmd", "events.subscribe"}});
    if (!topics.empty()) {
        JsonValue::Array arr;
        for (const auto &t : topics)
            arr.emplace_back(t);
        req.set("topics", JsonValue(std::move(arr)));
    }
    std::string payload = serializeJson(req) + "\n";
    if (!writeAllTimeout(fd, payload, deadline, error, timedOut))
        return timedOut ? ControlClientStatus::Timeout : ControlClientStatus::ConnectError;

    std::string buffer, line;
    bool eof = false;
    if (!readLineTimeout(fd, buffer, line, deadline, error, timedOut, eof))
        return timedOut ? ControlClientStatus::Timeout : ControlClientStatus::ConnectError;

    JsonValue ack;
    std::string parseErr;
    if (!parseJson(line, ack, parseErr, 12) || !ack.isObject() || !ack.find("ok") || !ack.find("ok")->asBool()) {
        error = "Subscription failed";
        if (const auto *e = ack.find("error"); e && e->isObject() && e->find("message"))
            error = e->find("message")->asString();
        return ControlClientStatus::CommandError;
    }

    watchStopped = 0;
    std::signal(SIGINT, handleWatchSignal);
    std::signal(SIGTERM, handleWatchSignal);

    while (!watchStopped) {
        size_t nl = buffer.find('\n');
        while (nl != std::string::npos) {
            std::string ev = trimLine(std::string_view(buffer).substr(0, nl));
            buffer.erase(0, nl + 1);
            if (!ev.empty() && !onEventLine(ev))
                return ControlClientStatus::Ok;
            nl = buffer.find('\n');
        }
        pollfd pfd{fd, POLLIN, 0};
        int ready = ::poll(&pfd, 1, 250);
        if (ready == 0)
            continue;
        if (ready < 0) {
            if (errno == EINTR)
                continue;
            error = errnoMessage("Watch poll failed");
            return ControlClientStatus::ConnectError;
        }
        char chunk[2048];
        ssize_t n = ::recv(fd, chunk, sizeof(chunk), 0);
        if (n == 0)
            return ControlClientStatus::Ok;
        if (n < 0) {
            if (errno == EINTR || errno == EAGAIN || errno == EWOULDBLOCK)
                continue;
            error = errnoMessage("Watch read failed");
            return ControlClientStatus::ConnectError;
        }
        buffer.append(chunk, size_t(n));
    }
    return ControlClientStatus::Ok;
#endif
}

int runControlCli(int argc, char **argv) {
#if !defined(_WIN32)
    std::signal(SIGPIPE, SIG_IGN);
#endif
    std::string explicitSocket;
    std::string instance;
    bool jsonOut = false;
    bool noPersist = false;
    int timeoutMs = 2000;
    std::vector<std::string> pos;

    for (int i = 2; i < argc; i++) {
        std::string arg = argv[i];
        auto needVal = [&]() -> std::string {
            if (i + 1 >= argc)
                throw std::runtime_error("Missing value for " + arg);
            return std::string(argv[++i]);
        };
        if (arg == "--help" || arg == "-h") {
            printCliUsage();
            return 0;
        } else if (arg == "--socket") {
            explicitSocket = needVal();
        } else if (arg == "--instance") {
            instance = needVal();
            if (!validInstanceName(instance))
                throw std::runtime_error("Invalid instance name (use letters, digits, '-' or '_')");
        } else if (arg == "--json") {
            jsonOut = true;
        } else if (arg == "--no-persist") {
            noPersist = true;
        } else if (arg == "--timeout") {
            timeoutMs = std::stoi(needVal());
            if (timeoutMs < 50 || timeoutMs > 60000)
                throw std::runtime_error("Timeout must be between 50 and 60000 ms");
        } else {
            pos.push_back(std::move(arg));
        }
    }

    if (pos.empty()) {
        printCliUsage();
        return 1;
    }

    auto socketPath = resolveClientSocketPath(explicitSocket, instance);

    // Streaming event watch mode.
    if (pos[0] == "watch") {
        std::vector<std::string> topics(pos.begin() + 1, pos.end());
        std::string err;
        auto st = controlWatchEvents(
            socketPath, topics,
            [](std::string_view line) {
                std::cout << line << "\n" << std::flush;
                return true;
            },
            err, timeoutMs);
        if (st != ControlClientStatus::Ok) {
            std::cerr << "ctl: " << err << "\n";
            return int(st);
        }
        return 0;
    }

    JsonValue req = JsonValue::object({{"id", 1}});
    std::string cmd;
    auto needArg = [&](size_t idx, const char *what) -> const std::string & {
        if (idx >= pos.size())
            throw std::runtime_error(std::string("Missing ") + what);
        return pos[idx];
    };

    if (pos[0] == "raw") {
        const auto &rawJson = needArg(1, "JSON payload");
        std::string err;
        if (!parseJson(rawJson, req, err, 12) || !req.isObject())
            throw std::runtime_error("Invalid JSON for raw: " + err);
        if (const auto *c = req.find("cmd"); c && c->isString())
            cmd = c->asString();
        jsonOut = true;
    } else if (pos[0] == "status" || pos[0] == "hello" || pos[0] == "quit") {
        cmd = pos[0];
        req.set("cmd", cmd);
    } else if (pos[0] == "pause" || pos[0] == "resume" || pos[0] == "toggle") {
        cmd = "sim." + pos[0];
        req.set("cmd", cmd);
    } else if (pos[0] == "speed") {
        cmd = "sim.speed";
        req.set("cmd", cmd);
        const auto &v = needArg(1, "speed value (0.25-4, faster, or slower)");
        double num = 0;
        if (parseDoubleStrict(v, num))
            req.set("value", num);
        else
            req.set("value", v);
    } else if (pos[0] == "reseed") {
        cmd = "sim.reseed";
        req.set("cmd", cmd);
        if (pos.size() >= 2)
            req.set("seed", double(std::stoul(pos[1])));
        if (noPersist)
            req.set("persist", false);
    } else if (pos[0] == "voyage") {
        const auto &sub = needArg(1, "voyage action (shot|cinematic)");
        cmd = "voyage." + sub;
        req.set("cmd", cmd);
        if (sub == "shot") {
            req.set("name", needArg(2, "shot name"));
            if (pos.size() > 4 || (pos.size() == 4 && pos[3] != "cut"))
                throw std::runtime_error("Expected voyage shot <name> [cut]");
            req.set("cut", pos.size() == 4);
        } else if (sub == "cinematic") {
            JsonValue val;
            if (pos.size() != 3 || !parseBoolWord(pos[2], val))
                throw std::runtime_error("Expected on, off, or toggle");
            req.set("on", std::move(val));
        } else
            throw std::runtime_error("Unknown voyage action: " + sub);
    } else if (pos[0] == "biome") {
        const auto &sub = needArg(1, "biome action (list|next|prev|set)");
        if (sub == "list" || sub == "next" || sub == "prev") {
            cmd = "biome." + sub;
            req.set("cmd", cmd);
        } else if (sub == "set") {
            cmd = "biome.set";
            req.set("cmd", cmd);
            const auto &target = needArg(2, "biome key, index, or 'random'");
            double idx = 0;
            if (parseDoubleStrict(target, idx))
                req.set("biome", idx);
            else
                req.set("biome", target);
        } else {
            throw std::runtime_error("Unknown biome action: " + sub);
        }
        if (noPersist && sub != "list")
            req.set("persist", false);
    } else if (pos[0] == "palette") {
        const auto &sub = needArg(1, "palette action (list|next|prev|set)");
        if (sub == "list" || sub == "next" || sub == "prev") {
            cmd = "palette." + sub;
            req.set("cmd", cmd);
        } else if (sub == "set") {
            cmd = "palette.set";
            req.set("cmd", cmd);
            const auto &target = needArg(2, "palette key or index");
            double idx = 0;
            if (parseDoubleStrict(target, idx))
                req.set("palette", idx);
            else
                req.set("palette", target);
        } else {
            throw std::runtime_error("Unknown palette action: " + sub);
        }
    } else if (pos[0] == "tank") {
        const auto &sub = needArg(1, "tank action (list|load)");
        if (sub == "list") {
            cmd = "tank.list";
            req.set("cmd", cmd);
        } else if (sub == "load") {
            cmd = "tank.load";
            req.set("cmd", cmd);
            req.set("tank", needArg(2, "tank id or name"));
            if (noPersist)
                req.set("persist", false);
        } else {
            throw std::runtime_error("Unknown tank action: " + sub);
        }
    } else if (pos[0] == "view") {
        cmd = "view.set";
        req.set("cmd", cmd);
        req.set("mode", needArg(1, "view mode (habitat|density|regulation)"));
    } else if (pos[0] == "currents") {
        cmd = "currents.set";
        req.set("cmd", cmd);
        JsonValue val;
        if (!parseBoolWord(needArg(1, "on|off|toggle"), val))
            throw std::runtime_error("Expected on, off, or toggle");
        req.set("on", std::move(val));
    } else if (pos[0] == "ui") {
        cmd = "ui.set";
        req.set("cmd", cmd);
        JsonValue val;
        if (!parseBoolWord(needArg(1, "on|off|toggle"), val))
            throw std::runtime_error("Expected on, off, or toggle");
        req.set("visible", std::move(val));
    } else if (pos[0] == "volume") {
        cmd = "sound.set";
        req.set("cmd", cmd);
        double v = 0;
        if (!parseDoubleStrict(needArg(1, "volume (0..1)"), v))
            throw std::runtime_error("Volume must be a number between 0 and 1");
        req.set("volume", v);
        if (noPersist)
            req.set("persist", false);
    } else if (pos[0] == "sound") {
        cmd = "sound.set";
        req.set("cmd", cmd);
        const auto &sub = needArg(1, "on|off|toggle|volume|theme");
        if (sub == "theme") {
            const auto &theme = needArg(2, "acoustic|synthesizer|sakura");
            if (!parseSoundTheme(theme))
                throw std::runtime_error("Expected acoustic, synthesizer, or sakura");
            req.set("theme", theme);
        } else if (sub == "volume") {
            double v = 0;
            if (!parseDoubleStrict(needArg(2, "volume (0..1)"), v))
                throw std::runtime_error("Volume must be a number between 0 and 1");
            req.set("volume", v);
        } else {
            JsonValue val;
            if (!parseBoolWord(sub, val))
                throw std::runtime_error("Expected on, off, toggle, volume, or theme");
            req.set("enabled", std::move(val));
        }
        if (noPersist)
            req.set("persist", false);
    } else if (pos[0] == "feed" || pos[0] == "tap") {
        cmd = pos[0];
        req.set("cmd", cmd);
        if (pos.size() >= 3) {
            double x = 0, y = 0;
            if (!parseDoubleStrict(pos[1], x) || !parseDoubleStrict(pos[2], y))
                throw std::runtime_error("Coordinates must be numbers in 0..1");
            req.set("x", x);
            req.set("y", y);
        } else if (pos.size() == 2) {
            throw std::runtime_error("Provide both x and y coordinates, or neither");
        }
    } else if (pos[0] == "notify") {
        cmd = "notify";
        req.set("cmd", cmd);
        needArg(1, "notification message");
        std::string text;
        for (size_t i = 1; i < pos.size(); i++) {
            if (i > 1)
                text.push_back(' ');
            text += pos[i];
        }
        req.set("text", std::move(text));
    } else {
        throw std::runtime_error("Unknown ctl command: " + pos[0] + ". Use 'ctl --help'.");
    }

    auto reply = controlSendRequest(socketPath, req, timeoutMs);
    if (reply.status != ControlClientStatus::Ok) {
        if (jsonOut && reply.response.isObject())
            std::cout << serializeJson(reply.response) << "\n";
        else
            std::cerr << "ctl: " << reply.error << "\n";
        return int(reply.status);
    }

    const JsonValue *res = reply.response.find("result");
    JsonValue empty = JsonValue::object();
    const JsonValue &payload = res ? *res : empty;
    if (jsonOut)
        std::cout << serializeJson(payload) << "\n";
    else
        printHumanResult(cmd, payload);
    return 0;
}

} // namespace tank
