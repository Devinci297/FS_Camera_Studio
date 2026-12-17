#pragma once
// Fakes for the module's adapters (design 2.0 §13.2): record every call so tests can assert ordering and the
// absence of writes, and let tests deliver simulator callbacks with arbitrary delay or reordering.

#include "backend.hpp"
#include "fscs/profiles/repository.hpp"

#include <deque>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace fscs::host {

class FakeBackend final : public ICameraBackend {
public:
    bool open = false;
    std::optional<bool> tracking = true;
    bool trackingWriteOk = true;
    std::optional<bool> headTracking() override { calls.push_back("tracking:read"); return tracking; }
    bool setHeadTracking(bool enabled) override { calls.push_back(enabled?"tracking:on":"tracking:off");if(trackingWriteOk)tracking=enabled;return trackingWriteOk; }
    std::vector<std::string> calls;  // "acquire", "release", "submit", "flag:interaction:on", "get", ...
    std::vector<SdkPose> submitted;
    std::optional<core::Vec3> actualWorldPosition;
    std::optional<core::Vec3> nativePilot;
    std::vector<std::string> presetNames;
    std::optional<SdkPose> presetBody, presetEye;
    std::vector<std::string> nativePresets() override { return presetNames; }
    std::optional<SdkPose> readPreset(Referential ref) override { return ref==Referential::SimObject ? presetBody : presetEye; }
    std::optional<core::Vec3> xpEye;
    int pilotReads = 0;
    std::optional<core::Vec3> nativePilotOrigin() override { ++pilotReads; return nativePilot; }
    void setAircraftEyepoint(const core::Vec3& eye) override { xpEye=eye; }
    std::optional<core::Vec3> worldCameraPosition() override { return actualWorldPosition; }
    std::vector<Referential> readFrames;
    std::deque<BackendEvent> inbox;

    bool tryConnect() override {
        calls.push_back("connect");
        open = true;
        return true;
    }
    void disconnect() override {
        calls.push_back("disconnect");
        open = false;
    }
    bool isOpen() const override { return open; }
    void dispatch(const std::function<void(BackendEvent)>& sink) override {
        while (!inbox.empty()) {
            auto ev = std::move(inbox.front());
            inbox.pop_front();
            sink(std::move(ev));
        }
    }
    bool requestStatus() override { calls.push_back("status"); return open; }
    bool acquire(const std::string&) override { calls.push_back("acquire"); return open; }
    bool release(const std::string&) override { calls.push_back("release"); return open; }
    bool submitPose(const SdkPose& p) override {
        calls.push_back("submit");
        submitted.push_back(p);
        return open;
    }
    bool setFlag(CameraFlag f, bool on) override {
        calls.push_back(std::string("flag:") + (f == CameraFlag::Interaction ? "interaction" : "ground") + (on ? ":on" : ":off"));
        return open;
    }
    bool requestCameraData(Referential ref) override { calls.push_back("get"); readFrames.push_back(ref); return open; }
    bool enumerateDefinitions() override { calls.push_back("enumerate"); return open; }
    bool setUsingDefinition(const std::string& n) override { calls.push_back("definition:" + n); return open; }

    std::size_t count(const std::string& call) const {
        std::size_t n = 0;
        for (const auto& c : calls) n += c == call;
        return n;
    }
};

class FakeServices final : public IModuleServices {
public:
    std::vector<std::string> sent;              // raw CommBus payloads to panels
    std::vector<std::string> mapped;            // latest mapped definitions
    std::string testInput;
    int controllerRequests = 0;
    int captureDevice = -1;
    std::uint64_t captureGeneration = 0;
    bool captureControllerInputs(int deviceId, std::uint64_t generation = 0) override { captureDevice = deviceId; captureGeneration = generation; return true; }
    // Gamepad sticks: the latest axis mapping, its mask, whether the group is on, and the axis listening device.
    std::vector<std::string> axes;
    bool axesMask = false, axesEnabled = false;
    int axisMaps = 0, axisCaptureDevice = -1;
    std::uint64_t axisCaptureGeneration = 0;
    std::vector<bool> axisEnableChanges;
    bool mapAxes(const std::vector<std::string>& defs, bool mask) override { axes = defs; axesMask = mask; axesEnabled = false; ++axisMaps; return true; }
    void setAxesEnabled(bool enabled) override { if (enabled != axesEnabled) axisEnableChanges.push_back(enabled); axesEnabled = enabled; }
    bool captureControllerAxes(int deviceId, std::uint64_t generation = 0) override { axisCaptureDevice = deviceId; axisCaptureGeneration = generation; return true; }
    int nearbyRequests = 0;
    std::vector<std::pair<std::string,std::uint32_t>> airportRequests;
    bool requestNearbyAirports() override { ++nearbyRequests; return true; }
    bool requestAirport(const std::string& code,std::uint32_t id) override {airportRequests.emplace_back(code,id);return true;}
    std::vector<double> trafficRequests;  // radius (meters) of each spotting traffic poll
    bool requestTraffic(double radiusMeters) override { trafficRequests.push_back(radiusMeters); return true; }
    std::vector<std::uint32_t> watchRequests;  // watchTrafficTarget calls (0 = stop)
    bool watchTrafficTarget(std::uint32_t objectId) override { watchRequests.push_back(objectId); return true; }
    bool nativeMouseEnabled = false;
    std::vector<bool> mouseEnableChanges;
    void setNativeMouseEnabled(bool enabled) override {
        if (enabled != nativeMouseEnabled) mouseEnableChanges.push_back(enabled);
        nativeMouseEnabled = enabled;
    }

    bool sendToPanels(const std::string& text) override {
        sent.push_back(text);
        return true;
    }
    bool mapInputs(const std::vector<std::string>& defs) override {
        mapped = defs;
        return true;
    }
    bool mapTestInput(const std::string& d) override {
        testInput = d;
        return true;
    }
    bool enumerateControllers() override {
        ++controllerRequests;
        return true;
    }
};

// In-memory storage. `failNextWrite` simulates a full disk; `tearNextWrite` stores only a prefix (power loss);
// `deferred` holds callbacks until `runDeferred()` (asynchronous IO).
class FakeStorage final : public profiles::IStorageDriver {
public:
    std::map<std::string, std::string> files;
    bool failNextWrite = false;
    bool tearNextWrite = false;
    bool deferred = false;
    std::vector<std::function<void()>> queue;
    int writes = 0;
    std::map<std::string, std::string> preparedExports;
    void prepareProfileExports(std::map<std::string, std::string> exports) override { preparedExports = std::move(exports); }
    // X-Camera files offered by Profiles > Import (only X-Plane's storage has any).
    std::vector<profiles::xcamera::File> xcameraFiles;
    std::map<std::string, profiles::xcamera::Source> xcameraSources;
    void listXCameraFiles(std::function<void(std::vector<profiles::xcamera::File>)> done) override { done(xcameraFiles); }
    void readXCameraFile(const std::string& id, std::function<void(std::optional<profiles::xcamera::Source>, std::string)> done) override {
        const auto it = xcameraSources.find(id);
        if (it == xcameraSources.end()) done(std::nullopt, "gone");
        else done(it->second, {});
    }

    void writeFile(const std::string& path, std::string bytes, std::function<void(bool, std::string)> done) override {
        auto op = [this, path, bytes = std::move(bytes), done]() mutable {
            ++writes;
            if (failNextWrite) {
                failNextWrite = false;
                done(false, "disk full");
                return;
            }
            if (tearNextWrite) {
                tearNextWrite = false;
                files[path] = bytes.substr(0, bytes.size() / 2);
                done(true, {});  // the device claims success; readback must catch it
                return;
            }
            files[path] = std::move(bytes);
            done(true, {});
        };
        if (deferred) queue.push_back(std::move(op));
        else op();
    }
    void readFile(const std::string& path, std::function<void(std::optional<std::string>)> done) override {
        auto op = [this, path, done] {
            auto it = files.find(path);
            done(it == files.end() ? std::nullopt : std::optional<std::string>(it->second));
        };
        if (deferred) queue.push_back(op);
        else op();
    }
    void listImportFiles(std::function<void(std::vector<std::string>, std::string)> done) override {
        auto op = [this, done] {
            std::vector<std::string> names;
            const std::string prefix = profiles::kProfileImportFolder;
            for (const auto& [path, bytes] : files)
                if (path.rfind(prefix, 0) == 0 && profiles::validProfileImportFilename(path.substr(prefix.size()))) names.push_back(path.substr(prefix.size()));
            done(std::move(names), {});
        };
        if (deferred) queue.push_back(op); else op();
    }
    void runDeferred() {
        while (!queue.empty()) {
            auto q = std::move(queue);
            queue.clear();
            for (auto& f : q) f();
        }
    }
};

}  // namespace fscs::host
