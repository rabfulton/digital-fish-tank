#include "control.hpp"
#include "audio.hpp"
#include "json_lite.hpp"
#include <atomic>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <limits>
#include <random>
#include <stdexcept>
#include <thread>

using namespace tank;

namespace {

void require(bool cond, const std::string &msg) {
    if (!cond)
        throw std::runtime_error("FAILED: " + msg);
}

void testJsonParserAndSerializer() {
    JsonValue v;
    std::string err;

    require(parseJson(R"({"id":1,"cmd":"biome.set","biome":"kelp_forest","persist":false,"arr":[1,2.5,null,true]})",
                      v, err),
            "parse valid object: " + err);
    require(v.isObject(), "root is object");
    require(v.find("id") && v.find("id")->asNumber() == 1.0, "id == 1");
    require(v.find("cmd") && v.find("cmd")->asString() == "biome.set", "cmd == biome.set");
    require(v.find("persist") && !v.find("persist")->asBool(), "persist == false");
    require(v.find("arr") && v.find("arr")->isArray() && v.find("arr")->asArray().size() == 4, "arr size 4");

    // Round-trip serialization
    std::string serialized = serializeJson(v);
    JsonValue v2;
    require(parseJson(serialized, v2, err), "round-trip parse: " + err);
    require(v2.find("biome")->asString() == "kelp_forest", "round-trip biome");

    // Unicode escapes including surrogate pair (U+1F41F fish emoji)
    require(parseJson(R"({"txt":"a\nb\t\"\\\u0041\uD83D\uDC1F"})", v, err), "unicode escapes: " + err);
    std::string expected = "a\nb\t\"\\A\xF0\x9F\x90\x9F";
    require(v.find("txt")->asString() == expected, "unicode decoded correctly");

    // Non-finite numbers serialize as null
    JsonValue badNum = JsonValue::object({{"n", std::numeric_limits<double>::quiet_NaN()}});
    require(serializeJson(badNum) == R"({"n":null})", "NaN serializes as null");

    // Rejections
    const char *badInputs[] = {
        "",
        "{",
        R"({"a":1} trailing)",
        R"({"a":01})",
        R"({"a":NaN})",
        "\"raw\nnewline\"",
        R"("\uD800")",
        "[[[[[[[[[[[[[[[[[[1]]]]]]]]]]]]]]]]]]", // depth > 16
    };
    for (const char *bad : badInputs) {
        JsonValue tmp;
        std::string e;
        require(!parseJson(bad, tmp, e, 16), std::string("should reject: ") + bad);
    }

    // Fuzz resilience on random/truncated bytes
    std::mt19937 rng(1337);
    for (int i = 0; i < 400; i++) {
        size_t len = rng() % 64;
        std::string s(len, '\0');
        for (size_t j = 0; j < len; j++)
            s[j] = char(rng() & 0xFF);
        JsonValue tmp;
        std::string e;
        (void)parseJson(s, tmp, e, 8);
    }
}

void testProtocolHelpers() {
    require(validInstanceName("main"), "valid simple name");
    require(validInstanceName("monitor_DP-1"), "valid dash/underscore");
    require(!validInstanceName(""), "reject empty");
    require(!validInstanceName("../escape"), "reject path traversal");
    require(!validInstanceName("has space"), "reject space");

    ControlRequest req;
    std::string err;
    require(parseControlLine(R"({"id":"abc","cmd":"status"})", req, err), "parse control line: " + err);
    require(req.cmd == "status", "cmd parsed");
    require(req.id.isString() && req.id.asString() == "abc", "string id preserved");

    require(!parseControlLine(R"({"id":1})", req, err), "missing cmd rejected");
    require(!parseControlLine(R"([1,2,3])", req, err), "non-object rejected");

    std::string okLine = formatControlReply(JsonValue(7), JsonValue::object({{"paused", true}}));
    JsonValue parsed;
    require(parseJson(okLine, parsed, err), "reply is valid JSON");
    require(parsed.find("id")->asNumber() == 7.0 && parsed.find("ok")->asBool(), "reply fields");

    std::string errLine = formatControlError(JsonValue(7), "bad_argument", "nope");
    require(parseJson(errLine, parsed, err), "error reply is valid JSON");
    require(!parsed.find("ok")->asBool() && parsed.find("error")->find("code")->asString() == "bad_argument",
            "error fields");

    std::string evLine = formatControlEvent("paused", JsonValue::object({{"paused", true}}));
    require(parseJson(evLine, parsed, err), "event is valid JSON");
    require(parsed.find("event")->asString() == "paused" && parsed.find("paused")->asBool(), "event fields");
}

void testSoundControl() {
    SoundControl sound{false, .42f, SoundTheme::Acoustic};
    std::string err;
    require(sound.update(JsonValue::object({{"theme", "synthesizer"}}), err) &&
                sound.theme == SoundTheme::Synthesizer && !sound.enabled && sound.volume == .42f,
            "theme alone should preserve master controls");
    require(sound.json().find("theme")->asString() == "synthesizer", "missing theme in sound response");
    for (auto bad : {JsonValue(1), JsonValue("missing"), JsonValue("nocturne"), JsonValue(nullptr)}) {
        require(!sound.update(JsonValue::object({{"enabled", true}, {"volume", .5}, {"theme", bad}}), err) &&
                    !sound.enabled && sound.volume == .42f && sound.theme == SoundTheme::Synthesizer,
                "invalid theme partially changed master controls");
    }
    require(sound.update(JsonValue::object({{"theme", "sakura"}}), err) &&
                sound.theme == SoundTheme::Sakura && !sound.enabled && sound.volume == .42f,
            "sakura theme switch should preserve master controls");
    require(sound.json().find("theme")->asString() == "sakura", "missing sakura theme in sound response");
    require(sound.update(JsonValue::object({{"enabled", "toggle"}, {"volume", .7}, {"theme", "acoustic"}}),
                         err) &&
                sound.enabled && sound.volume == .7f && sound.theme == SoundTheme::Acoustic,
            "combined sound update");
}

void testSocketRoundTripAndLocking() {
#ifdef _WIN32
    ControlServer server;
    std::string err;
    require(!server.start(defaultControlSocketPath(), err) && !server.running() &&
                err.find("Windows") != std::string::npos,
            "Windows reports unavailable socket transport");
#else
    auto tmpDir = std::filesystem::temp_directory_path() /
                  ("dft-control-test-" +
                   std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(tmpDir);
    struct Cleanup {
        std::filesystem::path dir;
        ~Cleanup() {
            std::error_code ec;
            std::filesystem::remove_all(dir, ec);
        }
    } cleanup{tmpDir};

    auto sockPath = tmpDir / "control.sock";

    // Create a stale file at the socket path and ensure server cleans it up.
    {
        std::ofstream stale(sockPath);
        stale << "stale";
    }

    ControlServer server;
    std::string err;
    require(server.start(sockPath, err), "start control server: " + err);
    require(server.running(), "server reports running");

    // Second server on same path must fail cleanly.
    ControlServer duplicate;
    std::string dupErr;
    require(!duplicate.start(sockPath, dupErr), "duplicate server rejected");
    require(dupErr.find("in use") != std::string::npos, "duplicate error mentions in use: " + dupErr);

    // Run a mini main-loop thread driving poll/dispatch/flush.
    std::atomic<bool> stopLoop{false};
    std::atomic<bool> triggerBroadcast{false};
    std::thread serverThread([&] {
        std::vector<ControlRequest> reqs;
        while (!stopLoop.load(std::memory_order_acquire)) {
            reqs.clear();
            server.poll(reqs);
            for (const auto &r : reqs) {
                if (r.cmd == "ping") {
                    server.reply(r.client, r.id, JsonValue::object({{"pong", true}}));
                } else if (r.cmd == "events.subscribe") {
                    server.subscribe(r.client, {});
                    server.reply(r.client, r.id, JsonValue::object({{"subscribed", true}}));
                } else {
                    server.fail(r.client, r.id, "unknown_command", "unknown");
                }
            }
            if (triggerBroadcast.exchange(false))
                server.broadcast("biome", JsonValue::object({{"key", "kelp_forest"}}));
            server.flush();
            std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
        server.stop();
    });

    // 1) Normal request/reply
    auto reply = controlSendRequest(sockPath, JsonValue::object({{"id", 42}, {"cmd", "ping"}}), 2000);
    require(reply.status == ControlClientStatus::Ok, "ping ok: " + reply.error);
    require(reply.response.find("id")->asNumber() == 42.0, "reply id matches");
    require(reply.response.find("result")->find("pong")->asBool(), "pong == true");

    // 2) Unknown command returns CommandError
    auto badReply = controlSendRequest(sockPath, JsonValue::object({{"id", 43}, {"cmd", "bogus"}}), 2000);
    require(badReply.status == ControlClientStatus::CommandError, "bogus returns CommandError");

    // 3) Watch events receives broadcast
    std::string receivedEvent;
    std::thread triggerThread([&] {
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        triggerBroadcast.store(true);
    });
    std::string watchErr;
    auto wst = controlWatchEvents(
        sockPath, {},
        [&](std::string_view line) {
            receivedEvent = std::string(line);
            return false; // stop after first event
        },
        watchErr, 2000);
    triggerThread.join();
    require(wst == ControlClientStatus::Ok, "watch ok: " + watchErr);
    JsonValue evJson;
    require(parseJson(receivedEvent, evJson, err), "event JSON valid: " + receivedEvent);
    require(evJson.find("event")->asString() == "biome" && evJson.find("key")->asString() == "kelp_forest",
            "received expected biome event");

    stopLoop.store(true, std::memory_order_release);
    serverThread.join();

    // Socket file must be cleaned up on stop()
    require(!std::filesystem::exists(sockPath), "socket unlinked on stop");

    // Connecting after stop must fail with ConnectError
    auto afterStop = controlSendRequest(sockPath, JsonValue::object({{"cmd", "ping"}}), 500);
    require(afterStop.status == ControlClientStatus::ConnectError, "connect error after stop");
#endif
}

} // namespace

int main() {
    try {
        testJsonParserAndSerializer();
        testProtocolHelpers();
        testSoundControl();
        testSocketRoundTripAndLocking();
        std::cout << "control_test: all checks passed\n";
        return 0;
    } catch (const std::exception &e) {
        std::cerr << "control_test: " << e.what() << "\n";
        return 1;
    }
}
