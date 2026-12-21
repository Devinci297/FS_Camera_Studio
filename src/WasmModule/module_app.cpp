#include "module_app.hpp"

#include "fscs/profiles/bindings.hpp"
#include "fscs/profiles/json_util.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cmath>

namespace fscs::host {

using profiles::CommitRequest;
using profiles::CommitResult;
using profiles::CommitStatus;
using protocol::AckStatus;
using protocol::Command;

namespace {

constexpr const char* kSlotA = "\\work\\fscs-store-a.json";
constexpr const char* kSlotB = "\\work\\fscs-store-b.json";
constexpr const char* kDiagnosticsFile = "\\work\\fscs-diagnostics.log";

// A preloaded type library links aliases to profile IDs, so renaming a camera
// or profile never loses its match. Explicit aircraft bindings take priority.
std::string matchAirliner(const profiles::StoreState& st, const Aircraft& aircraft) {
    // Streamed presets may have no readable package folder on disk. Match the
    // full reported title before falling back to a type shared across add-ons.
    if (!aircraft.title.empty()) {
        for (const auto& [id, rec] : st.profiles) {
            const auto& m = js::object(rec.current, "aircraftMatch");
            if (js::str(m, "strategy") != "none" || js::str(rec.current, "scope") == "airport") continue;
            for (const auto& title : js::array(m, "titles"))
                if (title == aircraft.title) return id;
        }
    }
    const auto& fleet = js::object(st.navigation, "airlinerLibrary");
    const auto& aliases = js::object(fleet, "aliases");
    if (aliases.empty()) return {};
    std::string chosen;
    int best = -1;
    for (const auto* field : {&aircraft.variantKey, &aircraft.modelKey, &aircraft.title}) {
        std::vector<std::string> tokens;
        std::string part;
        for (unsigned char c : *field) {
            if (std::isalnum(c)) part += static_cast<char>(std::toupper(c));
            else if (!part.empty()) { tokens.push_back(part); part.clear(); }
        }
        if (!part.empty()) tokens.push_back(part);
        for (std::size_t i = 0; i < tokens.size(); ++i) {
            std::string word;
            for (std::size_t j = i; j < tokens.size() && j < i + 5; ++j) {
                word += tokens[j];
                const auto& value = js::get(aliases, word.c_str());
                if (!value.is_array() || value.size() != 2 || !value[0].is_string() || !value[1].is_number_integer()) continue;
                const int rank = value[1].get<int>();
                if (rank <= best) continue;
                const auto it = st.profiles.find(value[0].get<std::string>());
                if (it == st.profiles.end() || js::str(it->second.current, "scope") == "airport" ||
                    js::str(js::object(it->second.current, "aircraftMatch"), "strategy") != "none") continue;
                chosen = it->first;
                best = rank;
            }
        }
    }
    return chosen;
}

// Latest-state events: only the newest payload matters, so they are coalesced and flushed at <= 10 Hz.
bool isStateEvent(const std::string& n) {
    return n == "SessionChanged" || n == "AircraftChanged" || n == "OwnershipChanged" || n == "CapabilitiesChanged" ||
           n == "ActiveCameraChanged" || n == "WalkaroundChanged" || n == "SelectionChanged" || n == "TemporaryLookChanged" || n == "ProfilesChanged";
}

// Pinning the mini panel is a global UI preference, saved on its own and never an unsaved edit (design 2.0 §4.3).
// Saved at once by UpdateDraft (never left as an unsaved edit): the mini pin and the saved spotting spots.
json withoutPreferences(json settings) {
    if (settings.is_object() && settings.contains("ui") && settings["ui"].is_object()) settings["ui"].erase("miniPinned");
    if (settings.is_object() && settings.contains("host") && settings["host"].is_object()) settings["host"].erase("spottingSpots");
    return settings;
}

json withoutRevision(json doc) {
    if (doc.is_object()) doc.erase("revision");
    return doc;
}

int pickGamepad(const std::vector<std::pair<int, std::string>>& controllers);  // gamepad sticks, below

core::ManualInput add(core::ManualInput a, const core::ManualInput& b) {
    a.lookRight += b.lookRight;
    a.lookUp += b.lookUp;
    a.moveForward += b.moveForward;
    a.moveRight += b.moveRight;
    a.moveUp += b.moveUp;
    a.zoomIn += b.zoomIn;
    a.fast = a.fast || b.fast;
    return a;
}

// Held host commands as motion, as the input router counts held bindings: each action once.
core::ManualInput hostManual(const std::map<std::pair<profiles::Action, int>, std::uint64_t>& held) {
    using profiles::Action;
    core::ManualInput m;
    for (const auto& [key, id] : held) {
        switch (key.first) {
            case Action::LookLeft: m.lookRight -= 1; break;
            case Action::LookRight: m.lookRight += 1; break;
            case Action::LookUp: m.lookUp += 1; break;
            case Action::LookDown: m.lookUp -= 1; break;
            case Action::MoveFast: m.fast = true; break;
            case Action::MoveForward: m.moveForward += 1; break;
            case Action::MoveBack: m.moveForward -= 1; break;
            case Action::MoveRight: m.moveRight += 1; break;
            case Action::MoveLeft: m.moveRight -= 1; break;
            case Action::MoveUp: m.moveUp += 1; break;
            case Action::MoveDown: m.moveUp -= 1; break;
            case Action::ZoomIn: m.zoomIn += 1; break;
            case Action::ZoomOut: m.zoomIn -= 1; break;
            default: break;
        }
    }
    return m;
}

core::ManualInput manualFromJson(const json& j) {
    core::ManualInput m;
    m.lookRight = js::num(j, "lookRight", 0);
    m.lookUp = js::num(j, "lookUp", 0);
    m.moveForward = js::num(j, "moveForward", 0);
    m.moveRight = js::num(j, "moveRight", 0);
    m.moveUp = js::num(j, "moveUp", 0);
    m.zoomIn = js::num(j, "zoomIn", 0);
    return m;
}

}  // namespace

ModuleApp::ModuleApp(ICameraBackend& camera, IModuleServices& services, profiles::IStorageDriver& storage, std::string bootId,
                     std::string appVersion)
    : services_(services),
      camera_(camera),
      storage_(storage),
      repo_(storage, kSlotA, kSlotB),
      coord_(camera, [this](const std::string& name, json payload) { onCoordinatorEvent(name, std::move(payload)); },
             [this](const std::string& v) { return qualification(v); }),
      bootId_(std::move(bootId)),
      appVersion_(std::move(appVersion)) {
    working_.settings = profiles::defaultSettingsDocument();
    working_.bindings = profiles::defaultBindingsDocument();
}

// ---------------------------------------------------------------------------------------------------------------
// Lifecycle

void ModuleApp::start(double now) {
    now_ = now;
    diag("module " + appVersion_ + " boot " + bootId_);
    repo_.load([this](std::vector<std::string> notes) { loadFromRepository(std::move(notes), now_); });
}

void ModuleApp::hostAction(profiles::Action action, int viewId, bool pressed, double now) {
    if (!profiles::actionTakesViewId(action)) viewId = 0;
    const std::pair<profiles::Action, int> key{action, viewId};
    if (pressed) {
        if (hostHeld_.count(key)) return;
        const std::uint64_t id = nextHostHold_++;
        hostHeld_[key] = id;
        coord_.onAction({action, viewId, true, id}, now);
        return;
    }
    const auto it = hostHeld_.find(key);
    if (it == hostHeld_.end()) return;
    const std::uint64_t id = it->second;
    hostHeld_.erase(it);
    coord_.onAction({action, viewId, false, id}, now);
}

void ModuleApp::shutdown(double now) {
    for (const auto& e : router_.releaseAll()) coord_.onAction(e, now);
    services_.setNativeMouseEnabled(false);
    coord_.release("Camera Studio is shutting down.", now);
}

void ModuleApp::loadFromRepository(std::vector<std::string> notes, double now) {
    const auto& st = repo_.committed();
    diag("storage ready: " + std::to_string(st.profiles.size()) + " profiles, transaction " + std::to_string(st.txn));
    working_.settings = st.settings;
    working_.bindings = st.bindings;
    lastCamera_ = js::object(st.navigation, "lastCamera");
    for (const auto& n : notes) {
        diag("storage: " + n);
        emitNow("FaultRaised", {{"code", "storage"}, {"message", n}});
    }
    const std::string last = js::str(st.navigation, "lastProfileId");
    if (st.profiles.count(last) && js::str(st.profiles.at(last).current,"scope")!="airport") openProfile(last, now);
    else for(const auto& [id,r]:st.profiles)if(js::str(r.current,"scope")!="airport"){openProfile(id,now);break;}
    // openProfile publishes the camera/settings only. Saved bindings must also be mapped on every boot.
    publishWorking(now, true);
    resolveAircraft_ = true;
    broadcastSnapshot();
}

void ModuleApp::update(double now) {
    now_ = now;
    if (controllerCaptureDevice_ >= 0) {
        const auto owner = instances_.find(controllerCaptureRequester_);
        if (now > controllerCaptureUntil_ || (owner != instances_.end() && now - owner->second.lastRenew > kLeaseSeconds))
            stopControllerCapture("timeout");
        else if (now >= controllerCapturePoll_) {
            services_.enumerateControllers();
            controllerCapturePoll_ = now + 2;
        }
    }
    if (axisCaptureDevice_ >= 0) {
        const auto owner = instances_.find(axisCaptureRequester_);
        if (now > axisCaptureUntil_ || (owner != instances_.end() && now - owner->second.lastRenew > kLeaseSeconds)) stopAxisCapture("timeout");
    }
    reassembler_.expire(now);
    if(repo_.loaded() && simRunning_ && now-lastAirportRefresh_>2){lastAirportRefresh_=now;refreshAirports(now);}
    for(auto it=airportJobs_.begin();it!=airportJobs_.end();) {if(now>it->second.deadline){emitNow("AirportPreview",{{"icao",it->second.icao},{"error","No scenery data received within 20 seconds."}},it->second.to);it=airportJobs_.erase(it);}else ++it;}
    if (resolveAircraft_ && repo_.loaded()) {
        resolveAircraft_ = false;
        resolveAircraftProfile(now);
    }
    if (repo_.loaded()) updatePilotCalibration(now);
    // UI gesture leases: expiry neutralises motion only, never releases the camera.
    for (auto it = gestures_.begin(); it != gestures_.end();) it = now > it->second.expires ? gestures_.erase(it) : std::next(it);
    core::ManualInput manual = add(router_.manualInput(), hostManual(hostHeld_));
    for (const auto& [token, g] : gestures_) manual = add(manual, g.input);
    updateGamepad(manual);
    coord_.setManualInput(manual);
    if (manual.moveForward || manual.moveRight || manual.moveUp || manual.lookRight || manual.lookUp)
        lastAutoSwitch_ = now; // Manual movement pauses the shared mode; it does not turn it off.
    updateAirportAuto(now);
    updateCinematic(now, manual.moveForward || manual.moveRight || manual.moveUp || manual.lookRight || manual.lookUp || manual.zoomIn || autoMouseDown_);
    updateSpotting(now);

    if (!testDefinition_.empty() && now > testUntil_) {
        services_.mapTestInput("");
        testDefinition_.clear();
    }
    for (auto& [id, inst] : instances_)
        if (!inst.lapsed && now - inst.lastRenew > kLeaseSeconds) inst.lapsed = true;

    updateMouseBlock();
    coord_.tick(now);
    if (saveViewsRequested_) {
        saveViewsRequested_ = false;
        if (!pendingCommit_) {
            protocol::Command c; c.uiInstanceId="module"; c.requestId="save-views-"+std::to_string(++msgCounter_); c.sessionEpoch=coord_.epoch();
            c.payload=json::object();
            if (coord_.ownership()==Ownership::Active) { c.action="BakeTemporaryLook"; coord_.handle(c,now); }
            c.action="CommitChanges"; handle(c,now);
        }
    }
    services_.setNativeMouseEnabled(controllerCaptureDevice_ < 0 && simRunning_ && !paused_ && !coord_.sweeping() && coord_.ownership() == Ownership::Active && profiles::parseHostSettings(working_.settings).mouseLookEnabled);
    flushState(now, false);
    writeDiagnostics(now);
}

void ModuleApp::onEvent(const BackendEvent& ev, double now) {
    now_ = now;
    cinematicEvent(ev, now);
    if(airportEvent(ev,now))return;
    if (const auto* m = std::get_if<backend_event::CommBusMessage>(&ev)) {
        onPanelText(m->data, now);
        return;
    }
    if (const auto* in = std::get_if<backend_event::InputEvent>(&ev)) {
        if (controllerCaptureDevice_ >= 0) return;
        if (in->test) {
            if (!testDefinition_.empty()) emitNow("InputTest", {{"definition", testDefinition_}, {"phase", in->down ? "down" : "up"}, {"value", in->value}});
            return;
        }
        const auto before = router_.manualInput();
        for (const auto& a : router_.onInput(in->index, in->down, in->value)) {
            if (a.pulse && (paused_ || !simRunning_)) continue;
            if (a.pulse && in->wheelClicks) {
                if (coord_.wheelZoom(a.action, in->wheelClicks)) {
                    lastAutoSwitch_ = now;
                    if (cinematicOn_) cinematic_.manualInput(now);
                }
                continue;
            }
            coord_.onAction(a, now);
        }
        const auto after = router_.manualInput();
        if (before.moveForward != after.moveForward || before.moveRight != after.moveRight ||
            before.moveUp != after.moveUp || before.fast != after.fast) {
            diag("movement " + js::dump({{"forward", after.moveForward}, {"right", after.moveRight},
                 {"up", after.moveUp}, {"fast", after.fast}}));
        }
        return;
    }
    if (std::holds_alternative<backend_event::Connected>(ev)) {
        // A new SimConnect connection has no axis mappings yet: map them again (bindings follow their own path).
        gamepadMapping_.clear();
        gamepadOn_ = false;
        configureGamepad(profiles::parseHostSettings(working_.settings));
    }
    if (const auto* axis = std::get_if<backend_event::AxisInput>(&ev)) {
        if (!gamepadOn_) return;
        gamepad_.onAxis(axis->index, axis->value);
        if (gamepadSamples_ < 3) {
            ++gamepadSamples_;
            diag("gamepad axis " + (axis->index < gamepad_.definitions().size() ? gamepad_.definitions()[axis->index] : std::string("?")) +
                 " raw=" + std::to_string(axis->value));
        }
        return;
    }
    if (const auto* sample = std::get_if<backend_event::ControllerAxis>(&ev)) {
        if (axisCaptureDevice_ < 0 || sample->deviceId != axisCaptureDevice_ || sample->captureGeneration != axisCaptureGeneration_) return;
        const auto found = axisListener_.onSample(sample->axis, sample->value);
        if (!found) return;
        const auto selected = std::find_if(controllers_.begin(), controllers_.end(), [&](const auto& item) { return item.first == axisCaptureDevice_; });
        std::string name = selected == controllers_.end() ? "Controller" : selected->second;
        if (name.size() > 100) name.resize(100);
        while (!name.empty() && !js::validUtf8(name)) name.pop_back();
        const json axis{{"function", axisCaptureFunction_},
                        {"definition", "joystick:" + std::to_string(axisCaptureDevice_) + ":" + kGamepadAxisNames[static_cast<std::size_t>(found->axis)]},
                        {"label", name + " - " + kGamepadAxisLabels[static_cast<std::size_t>(found->axis)]},
                        {"rest", found->rest}, {"full", found->full}, {"deviceId", axisCaptureDevice_}, {"deviceName", name}};
        diag("axis capture found " + js::dump(axis));
        emitNow("ControllerAxisCaptured", {{"axis", axis}, {"captureId", axisCaptureId_}}, axisCaptureRequester_);
        stopAxisCapture("stopped");
        return;
    }
    if (const auto* mapping = std::get_if<backend_event::InputMappingStatus>(&ev)) {
        diag("input mapping result " + js::dump({{"ready", mapping->ready}, {"definitions", mapping->definitions},
             {"failedCalls", mapping->failedCalls}, {"code", mapping->code}}));
        return;
    }
    if (const auto* c = std::get_if<backend_event::ControllersList>(&ev)) {
        controllers_ = c->controllers;
        if (controllerCaptureDevice_ >= 0 && std::none_of(controllers_.begin(), controllers_.end(),
            [&](const auto& controller) { return controller.first == controllerCaptureDevice_; })) stopControllerCapture("disconnected");
        if (axisCaptureDevice_ >= 0 && std::none_of(controllers_.begin(), controllers_.end(),
            [&](const auto& controller) { return controller.first == axisCaptureDevice_; })) stopAxisCapture("disconnected");
        if (gamepad_.standard() && pickGamepad(controllers_) != gamepadStandardDevice_) configureGamepad(profiles::parseHostSettings(working_.settings));
        json list = json::array();
        for (const auto& [id, name] : controllers_) list.push_back({{"deviceId", id}, {"name", name}});
        emitNow("ControllersListed", {{"controllers", list}});
        return;
    }
    if (const auto* mapping = std::get_if<backend_event::ControllerCaptureMappingStatus>(&ev)) {
        if (controllerCaptureDevice_ < 0 || mapping->deviceId != controllerCaptureDevice_ ||
            mapping->generation != controllerCaptureGeneration_) return;
        diag("controller capture mapping: " + mapping->stage + " " + mapping->definition +
             " code=" + std::to_string(mapping->code) + (mapping->ready ? " available" : " failed"));
        if (!mapping->ready) stopControllerCapture("error");
        return;
    }
    if (const auto* button = std::get_if<backend_event::ControllerButton>(&ev)) {
        if (button->deviceId != controllerCaptureDevice_ || controllerCaptureDevice_ < 0 ||
            button->captureGeneration != controllerCaptureGeneration_ || button->button < 0 || button->button >= 32 || controllerCaptureHat_ >= 0) return;
        if (button->down && controllerCaptureButton_ < 0) controllerCaptureButton_ = button->button;
        if (!button->down && button->button == controllerCaptureButton_)
            completeControllerCapture(":button:" + std::to_string(button->button), "Button " + std::to_string(button->button + 1));
        return;
    }
    if (const auto* hat = std::get_if<backend_event::ControllerHat>(&ev)) {
        if (hat->deviceId != controllerCaptureDevice_ || controllerCaptureDevice_ < 0 ||
            hat->captureGeneration != controllerCaptureGeneration_ || hat->hat != 0 || controllerCaptureButton_ >= 0) return;
        if (hat->angle <= 35999 && controllerCaptureHat_ < 0) {
            controllerCaptureHat_ = hat->hat;
            // Bind a single cardinal direction. Exact diagonals choose the clockwise
            // cardinal (NE -> right, SE -> down, SW -> left, NW -> up), never two actions.
            static const char* directions[] = {"up", "right", "down", "left"};
            controllerCaptureDirection_ = directions[((hat->angle + 4500) % 36000) / 9000];
        }
        if (hat->angle > 35999 && hat->hat == controllerCaptureHat_)
            completeControllerCapture(":POV:" + std::to_string(hat->hat), "Hat " + std::to_string(hat->hat + 1) + " " + controllerCaptureDirection_, controllerCaptureDirection_);
        return;
    }
    if (const auto* p = std::get_if<backend_event::Paused>(&ev)) {
        const bool resumed = paused_ && !p->paused;
        paused_ = p->paused;
        // JS does not process events while paused; resume every surface from one fresh snapshot.
        if (resumed) broadcastSnapshot();
    }
    if (const auto* r = std::get_if<backend_event::SimRunning>(&ev)) {
        simRunning_ = r->running;
        if (!simRunning_) { stopControllerCapture("stopped"); stopAxisCapture("stopped"); }
    }
    if (std::holds_alternative<backend_event::FlightLoaded>(ev) || std::holds_alternative<backend_event::Disconnected>(ev)) {
        stopControllerCapture("disconnected");
        stopAxisCapture("disconnected");
        gamepad_.neutral();
        stopAutoSpot("A new flight was loaded.");
        for (const auto& a : router_.releaseAll()) coord_.onAction(a, now);
    }
    if (const auto* loaded=std::get_if<backend_event::AircraftLoaded>(&ev); loaded && loaded->aircraftPath!=coord_.aircraft().aircraftPath) lastAircraft_.erase("geometry");
    if(std::holds_alternative<backend_event::Disconnected>(ev))lastAircraft_.erase("geometry");
    if (const auto* study=std::get_if<backend_event::AircraftGeometry>(&ev)) {
        if(study->aircraftPath==coord_.aircraft().aircraftPath) {
            lastAircraft_["geometry"]=study->geometry;
            emitState("AircraftChanged",lastAircraft_);
        }
    }
    coord_.onBackendEvent(ev, now);
}

void ModuleApp::completeControllerCapture(const std::string& suffix, const std::string& label, const std::string& pov) {
    const auto selected = std::find_if(controllers_.begin(), controllers_.end(), [&](const auto& item) { return item.first == controllerCaptureDevice_; });
    std::string name = selected == controllers_.end() ? "Controller" : selected->second;
    if (name.size() > 100) name.resize(100);
    while (!name.empty() && !js::validUtf8(name)) name.pop_back();
    json input{{"kind", "joystick"}, {"deviceId", controllerCaptureDevice_}, {"deviceName", name},
        {"definition", "joystick:" + std::to_string(controllerCaptureDevice_) + suffix}, {"label", name + " - " + label}};
    if (!pov.empty()) input["pov"] = pov;
    emitNow("ControllerInputCaptured", {{"input", input}, {"captureId", controllerCaptureId_}}, controllerCaptureRequester_);
    stopControllerCapture("stopped");
}

void ModuleApp::stopAxisCapture(const std::string& state) {
    if (axisCaptureDevice_ < 0) return;
    const auto device = axisCaptureDevice_;
    const auto requester = axisCaptureRequester_;
    const auto captureId = axisCaptureId_;
    services_.captureControllerAxes(-1);
    diag("axis capture " + state + " device=" + std::to_string(device));
    axisCaptureDevice_ = -1;
    axisCaptureRequester_.clear(); axisCaptureId_.clear(); axisCaptureFunction_.clear();
    emitNow("AxisCaptureStatus", {{"state", state}, {"deviceId", device}, {"captureId", captureId}}, requester);
}

namespace {
// The controller the standard layout uses: the first that names itself a gamepad, else the first generic controller or
// pad. Joysticks, yokes, throttles and pedals are never picked: the user assigns those with Listen.
int pickGamepad(const std::vector<std::pair<int, std::string>>& controllers) {
    const auto lower = [](std::string s) { for (auto& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c))); return s; };
    const auto has = [](const std::string& s, std::initializer_list<const char*> words) {
        return std::any_of(words.begin(), words.end(), [&](const char* w) { return s.find(w) != std::string::npos; });
    };
    for (int pass = 0; pass < 2; ++pass)
        for (const auto& [id, raw] : controllers) {
            const std::string name = lower(raw);
            if (id < 0 || has(name, {"keyboard", "mouse", "touch", "yoke", "throttle", "pedal", "rudder", "stick", "hotas", "joystick"})) continue;
            if (pass == 0 ? has(name, {"xbox", "xinput", "gamepad", "game pad", "dualsense", "dualshock", "wireless controller"})
                          : has(name, {"controller", "pad"}))
                return id;
        }
    return -1;
}
}  // namespace

json ModuleApp::gamepadState() const {
    std::string name;
    for (const auto& [id, n] : controllers_) if (id == gamepadStandardDevice_) name = n;
    return {{"mode", gamepad_.standard() ? "standard" : "custom"}, {"deviceId", gamepad_.standard() && gamepadStandardDevice_ >= 0 ? json(gamepadStandardDevice_) : json(nullptr)},
            {"deviceName", gamepad_.standard() && gamepadStandardDevice_ >= 0 ? json(name) : json(nullptr)}};
}

void ModuleApp::configureGamepad(const profiles::HostSettings& settings) {
    gamepadSticksEnabled_ = settings.gamepadSticksEnabled;
    gamepadBlocksAircraft_ = settings.gamepadBlocksAircraft;
    // No motion assigned: the standard layout on the gamepad found among the controllers, like the simulator's own
    // drone camera, with nothing to set up. Any Listen assignment switches to the assigned motions only.
    const bool standard = settings.gamepadAxes.empty();
    if (standard) gamepadStandardDevice_ = pickGamepad(controllers_);
    const auto& definitions = standard ? gamepad_.configureStandard(gamepadStandardDevice_, settings.gamepadDeadzone)
                                       : gamepad_.configure(settings.gamepadAxes, settings.gamepadDeadzone);
    const json state = gamepadState();
    if (state != gamepadStateSent_) {
        gamepadStateSent_ = state;
        emitNow("GamepadChanged", state);
    }
    std::string key = settings.gamepadBlocksAircraft ? "mask" : "pass";
    for (const auto& d : definitions) key += "|" + d;
    gamepadWanted_ = key;
    // The mapping itself waits for the first drone view (updateGamepad): no input subscriptions while the
    // simulator starts or loads a flight. A changed mapping turns the current one off until then.
    if (key != gamepadMapping_ && gamepadOn_) {
        services_.setAxesEnabled(false);
        gamepadOn_ = false;
        gamepad_.neutral();
    }
}

void ModuleApp::updateGamepad(core::ManualInput& manual) {
    const bool droneShown = simRunning_ && !paused_ && coord_.freeCameraShown();
    // The standard layout without a gamepad yet: look for one while a drone is shown (the list arrives as an event).
    if (gamepadSticksEnabled_ && gamepad_.standard() && gamepad_.empty() && droneShown && now_ >= gamepadNextEnumerate_) {
        gamepadNextEnumerate_ = now_ + 5;
        services_.enumerateControllers();
    }
    // Only while a drone is on screen and nothing listens for inputs: elsewhere the sticks stay the simulator's.
    const bool on = gamepadSticksEnabled_ && !gamepad_.empty() && axisCaptureDevice_ < 0 && controllerCaptureDevice_ < 0 && droneShown;
    if (on && gamepadMapping_ != gamepadWanted_) {
        gamepadMapping_ = gamepadWanted_;
        gamepad_.neutral();
        const bool mapped = services_.mapAxes(gamepad_.definitions(), gamepadBlocksAircraft_);
        diag("gamepad axes: " + std::to_string(gamepad_.definitions().size()) + (mapped ? " mapped" : " failed") +
             (gamepadBlocksAircraft_ ? " (masked from the aircraft while a drone is shown)" : ""));
    }
    if (on != gamepadOn_) {
        gamepadOn_ = on;
        gamepad_.neutral();  // nothing held over from before; the first new samples arrive within about 0.2 s
        gamepadSamples_ = 0;
        services_.setAxesEnabled(on);
        diag(std::string("gamepad sticks ") + (on ? "on" : "off"));
    }
    if (on) manual = add(manual, gamepad_.input());
}

void ModuleApp::stopControllerCapture(const std::string& state) {
    if (controllerCaptureDevice_ < 0) return;
    const auto device = controllerCaptureDevice_;
    const auto requester = controllerCaptureRequester_;
    const auto captureId = controllerCaptureId_;
    services_.captureControllerInputs(-1);
    diag("controller capture " + state + " device=" + std::to_string(device));
    controllerCaptureDevice_ = controllerCaptureButton_ = controllerCaptureHat_ = -1;
    controllerCaptureDirection_.clear();
    controllerCaptureRequester_.clear(); controllerCaptureId_.clear();
    emitNow("ControllerCaptureStatus", {{"state", state}, {"deviceId", device}, {"captureId", captureId}}, requester);
}

// ---------------------------------------------------------------------------------------------------------------
// Panel transport

void ModuleApp::send(const json& message) {
    const std::string text = js::dump(message);
    for (const auto& piece : protocol::chunk(text, "m" + bootId_.substr(0, 8) + "-" + std::to_string(++msgCounter_)))
        services_.sendToPanels(piece);
}

void ModuleApp::setHostPanelInput(bool pointerOver, bool typing, double now) {
    hostPointerOver_ = pointerOver;
    updateMouseBlock();
    for (const auto& e : router_.setTextFocus(typing)) coord_.onAction(e, now);
}

bool ModuleApp::pointerOverPanel() const {
    if (hostPointerOver_.has_value()) return *hostPointerOver_;
    return std::any_of(instances_.begin(), instances_.end(), [](const auto& kv) {
        return kv.second.pointerOver && kv.second.visible && !kv.second.lapsed;
    });
}

void ModuleApp::updateMouseBlock() {
    coord_.setMouseInputBlocked(pointerOverPanel());
}

bool ModuleApp::anyVisibleLease() const {
    return std::any_of(instances_.begin(), instances_.end(), [](const auto& kv) { return kv.second.visible && !kv.second.lapsed; });
}

void ModuleApp::emitState(const std::string& name, json payload) { pendingState_[name] = std::move(payload); }

void ModuleApp::emitNow(const std::string& name, json payload, const std::string& to) {
    send(protocol::makeEvent(name, ++seq_, bootId_, coord_.epoch(), std::move(payload), to));
}

void ModuleApp::flushState(double now, bool force) {
    if (pendingState_.empty()) return;
    if (!force && (paused_ || !anyVisibleLease() || now - lastFlush_ < kStateFlushSeconds)) return;
    lastFlush_ = now;
    auto pending = std::move(pendingState_);
    pendingState_.clear();
    for (auto& [name, payload] : pending) send(protocol::makeEvent(name, ++seq_, bootId_, coord_.epoch(), std::move(payload)));
}

void ModuleApp::broadcastSnapshot(const std::string& to) {
    pendingState_.clear();  // the snapshot supersedes any coalesced state
    emitNow("Snapshot", snapshot(), to);
}

void ModuleApp::reply(const Command& c, AckStatus s, const std::string& reason, json result) {
    if (s == AckStatus::Rejected) diag("rejected " + c.action + " from " + c.uiInstanceId + ": " + reason);
    send(protocol::makeAck(c, s, reason, std::move(result)));
}

json ModuleApp::snapshot() const {
    const json displayProfile=combinedProfile();
    json hasCommitted = json::object();
    const json committed = working_.profile.is_object() ? committedProfile(js::str(working_.profile, "profileId")) : json(nullptr);
    if (displayProfile.is_object())
        for (const auto& cam : js::array(displayProfile, "cameras")) {
            bool found = false;
            for (const auto& c : js::array(committed, "cameras")) found = found || js::str(c, "id") == js::str(cam, "id");
            const auto airport=airportDrafts_.find(js::str(cam,"airportIcao"));
            if(airport!=airportDrafts_.end()) {
                const auto savedAirport=committedProfile(js::str(airport->second,"profileId"));
                for(const auto& c:js::array(savedAirport,"cameras"))found=found||js::str(c,"id")==js::str(cam,"id");
            }
            hasCommitted[js::str(cam, "id")] = found;
        }
    const char* session = !repo_.loaded() ? "Initializing" : coord_.blockReason().find("not running") != std::string::npos ? "Discovering"
                          : !coord_.aircraft().known() ? "Discovering" : !simRunning_ ? "Suspended" : "Ready";
    json active{{"profileId", coord_.profile() ? json(coord_.profile()->profileId) : json(nullptr)},
                {"cameraId", coord_.activeCameraId().empty() || coord_.spotOverlay() ? json(nullptr) : json(coord_.activeCameraId())},
                {"peeking", false},
                {"transitioning", coord_.engine().transitioning()},
                {"glance", coord_.glanceJson()}};
    return {{"moduleBootId", bootId_},
            {"sessionEpoch", coord_.epoch()},
            {"appVersion", appVersion_},
            {"session", session},
            {"aircraft", lastAircraft_},
            {"ownership", {{"state", toString(coord_.ownership())}, {"gameControlled", coord_.gameControlled()}, {"reason", coord_.stateReason()}}},
            {"capabilities", coord_.capabilitiesJson()},
            {"activeCamera", active},
            {"walkaround", coord_.walkaroundJson()},
            {"selection", {{"profileId", displayProfile.is_object() ? js::get(displayProfile, "profileId") : json(nullptr)},
                           {"cameraId", selection_.empty() ? json(nullptr) : json(selection_)}}},
            {"profiles", profilesList()},
            {"working", {{"profile", displayProfile},
                         {"settings", working_.settings},
                         {"bindings", working_.bindings},
                         {"draftRevision", working_.draftRevision},
                         {"dirty", {{"profile", working_.dirtyProfile}, {"aircraftProfile", aircraftDirty()}, {"airport", airportDirty()}, {"settings", working_.dirtySettings}, {"bindings", working_.dirtyBindings}}},
                         {"committedRevision", js::get(committed, "revision")},
                         {"hasCommittedVersion", hasCommitted}}},
            {"pendingCommit", pendingCommit_ ? json(pendingCommit_->requestId) : json(nullptr)},
            {"airports", airportState()},
            {"cinematic", cinematicState()},
            {"traffic", trafficState()},
            {"spotting", spottingState()},
            {"gamepad", gamepadState()},
            {"controllers", [this] {
                 json list = json::array();
                 for (const auto& [id, name] : controllers_) list.push_back({{"deviceId", id}, {"name", name}});
                 return list;
             }()}};
}

void ModuleApp::onPanelText(const std::string& text, double now) {
    auto whole = reassembler_.feed(text, now);
    if (!whole) return;
    json j = js::parse(*whole);
    std::string why;
    auto cmd = Command::fromJson(j, &why);
    if (!cmd) {
        if (j.is_object()) {
            Command fake;
            fake.requestId = js::str(j, "requestId");
            fake.uiInstanceId = js::str(j, "uiInstanceId");
            reply(fake, AckStatus::Rejected, why);
        }
        return;
    }
    handle(*cmd, now);
}

// ---------------------------------------------------------------------------------------------------------------
// Commands

json ModuleApp::forward(const Command& c, double now) {
    json ack = coord_.handle(c, now);
    const std::string status = js::str(ack, "status");
    if (c.action != "MouseLookDelta" || status == "Rejected")
        diag(c.action + " -> " + status + (status == "Rejected" ? ": " + js::str(ack, "reason") : std::string()) +
         " (epoch sent " + std::to_string(c.sessionEpoch) + ", current " + std::to_string(coord_.epoch()) + ")");
    return ack;
}

void ModuleApp::handle(const Command& c, double now) {
    const std::string& a = c.action;
    const json& p = c.payload;

    if (a == "ReleaseCamera") {  // priority: always, regardless of boot/epoch/state
        if (viewCalibration_.running()) viewCalibration_.cancel(coord_,now);
        coord_.release("Camera released", now);
        reply(c, AckStatus::Completed);
        return;
    }
    if (a == "Hello") {
        instances_[c.uiInstanceId] = {js::str(p, "surface", "main"), now, true, false};
        reply(c, AckStatus::Completed, {}, {{"moduleBootId", bootId_}});
        emitNow("Snapshot", snapshot(), c.uiInstanceId);
        return;
    }
    if (a == "RequestSnapshot") {
        if (auto it = instances_.find(c.uiInstanceId); it != instances_.end()) {
            it->second.lastRenew = now;
            it->second.lapsed = false;
        }
        reply(c, AckStatus::Completed);
        emitNow("Snapshot", snapshot(), c.uiInstanceId);
        return;
    }
    if (!c.moduleBootId.empty() && c.moduleBootId != bootId_) {
        reply(c, AckStatus::Rejected, "staleBoot");
        return;
    }
    if (a == "RenewLease") {
        auto& inst = instances_[c.uiInstanceId];
        const bool wasHidden = inst.lapsed || !inst.visible;
        inst.lastRenew = now;
        inst.lapsed = false;
        inst.visible = js::boolean(p, "visible", true);
        if (inst.surface.empty()) inst.surface = "main";
        reply(c, AckStatus::Completed);
        if (wasHidden && inst.visible) emitNow("Snapshot", snapshot(), c.uiInstanceId);
        return;
    }
    if (!repo_.loaded()) {
        reply(c, AckStatus::Rejected, "Camera Studio is still starting.");
        return;
    }

    if(handleAirport(c,now))return;
    if (handleCinematic(c, now)) return;
    if (handleSpotting(c, now)) return;

    // Navigation and camera control -------------------------------------------------------------------------
    if (a == "RecalibratePilot") {
        if (resolveAircraft_ || pilotChanged_ || pilotEpoch_ != coord_.epoch() || !coord_.profile() ||
            js::str(p,"profileId") != coord_.profile()->profileId || !pilot_.applied ||
            pilot_.state == PilotCalibration::State::Saving)
            return reply(c,AckStatus::Rejected,"Wait for the aircraft and profile to finish loading.");
        if (coord_.ownership()!=Ownership::Observing || coord_.gameControlled() || !simRunning_ || coord_.qualificationSession())
            return reply(c,AckStatus::Rejected,"Release the camera and return to the default Pilot view first.");
        pilot_.measureAgain(now);
        viewCalibration_.begin(storage_,coord_,pilot_.identity,now,true);
        viewCalibration_.setFactoryPilot(factoryPilot_.value_or(core::Vec3{}));
        coord_.setPilotOffset(std::nullopt);
        return reply(c,AckStatus::Completed);
    }
    if (a == "SelectCamera") {
        const std::string id = js::str(p, "cameraId");
        if (!coord_.profile() || !coord_.profile()->camera(id)) return reply(c, AckStatus::Rejected, "That camera is not in the open profile.");
        selectCamera(id);
        return reply(c, AckStatus::Completed);
    }
    if (a == "ActivateCamera" || a == "EnableCamera") {
        Command fwd = c;
        fwd.action = "ActivateCamera";
        if (a == "EnableCamera") {
            const std::string target = selection_.empty() ? selectionFallback() : selection_;
            if (target.empty()) return reply(c, AckStatus::Rejected, "Select a view first.");
            fwd.payload = {{"cameraId", target}};
        }
        json ack = forward(fwd, now);
        if (js::str(ack, "status") == "Accepted") selectCamera(js::str(fwd.payload, "cameraId"));
        ack["to"] = c.uiInstanceId;
        ack["requestId"] = c.requestId;
        send(ack);
        return;
    }
    if (a == "BeginPeek" || a == "EndPeek" || a == "CycleCamera" || a == "NextCategory" || a == "ReturnToPilot" ||
        a == "RecenterLook" || a == "CancelMotion" || a == "BakeTemporaryLook" || a == "EnumerateDefinitions" ||
        a == "CaptureView" || a == "SeedFromDefinition" || a == "MouseLookDelta" || a == "StartWalkaround" || a == "StopWalkaround") {
        if (a == "CaptureView" || a == "SeedFromDefinition") captureRequester_ = c.uiInstanceId;
        send(forward(c, now));
        return;
    }
    if (a == "DroneHere") {  // read-only: where a free camera dropped now would be (doc/protocol.md 5)
        send(forward(c, now));
        return;
    }
    if (a == "BeginGesture" || a == "RenewGesture") {
        const std::string token = js::str(p, "gestureToken");
        if (token.empty()) return reply(c, AckStatus::Rejected, "missing gestureToken");
        auto& g = gestures_[token];
        if (js::has(p, "input")) g.input = manualFromJson(js::get(p, "input"));
        g.expires = now + kGestureLeaseSeconds;
        return reply(c, AckStatus::Completed);
    }
    if (a == "EndGesture") {
        gestures_.erase(js::str(p, "gestureToken"));
        return reply(c, AckStatus::Completed);
    }
    if (a == "PointerOverPanel") {
        if (hostPointerOver_.has_value()) return reply(c, AckStatus::Completed);
        const auto it = instances_.find(c.uiInstanceId);
        if (it != instances_.end()) it->second.pointerOver = js::boolean(p, "over", false);
        if (js::boolean(p, "cancelDrag", false)) coord_.cancelMouseDrag();
        updateMouseBlock();
        return reply(c, AckStatus::Completed);
    }
    if (a == "TextFocus") {
        if (hostPointerOver_.has_value()) return reply(c, AckStatus::Completed);
        for (const auto& e : router_.setTextFocus(js::boolean(p, "focused", false))) coord_.onAction(e, now);
        return reply(c, AckStatus::Completed);
    }
    if (a == "TestBinding") {
        const json& b = js::get(p, "binding");
        auto action = profiles::parseAction(js::str(b, "action"));
        if (!action) return reply(c, AckStatus::Rejected, "Unknown action.");
        const int viewId = static_cast<int>(js::integer(b, "viewId", 0));
        if (profiles::actionIsContinuous(*action) || *action == profiles::Action::Binoculars) {
            return reply(c, AckStatus::Completed, {}, {{"dispatched", false}, {"message", "Close the editor and use the assigned input in the simulator to test this held or wheel control."}});
        }
        coord_.onAction({*action, viewId, true, 0}, now);
        // Peek and hold-to-glance stay on their view when tested; a release would return at once.
        if (!profiles::actionIsContinuous(*action) && *action != profiles::Action::PeekView && *action != profiles::Action::GlanceHold) coord_.onAction({*action, viewId, false, 0}, now);
        return reply(c, AckStatus::Completed, {}, {{"dispatched", true}, {"note", "Command sent. Watch the simulator view to confirm it moved."}});
    }
    if (a == "ListControllers") {
        if (!services_.enumerateControllers()) return reply(c, AckStatus::Rejected, "Controllers can be listed once a flight is loaded.");
        return reply(c, AckStatus::Accepted);
    }
    if (a == "TestInput") {
        stopControllerCapture("stopped");
        auto spec = profiles::InputSpec::fromJson(js::get(p, "input"));
        if (!spec) return reply(c, AckStatus::Rejected, "That input is not one the simulator accepts.");
        if (!services_.mapTestInput(spec->definition)) return reply(c, AckStatus::Rejected, "Inputs can be tested once a flight is loaded.");
        testDefinition_ = spec->definition;
        testUntil_ = now + kInputTestSeconds;
        return reply(c, AckStatus::Accepted, {}, {{"seconds", kInputTestSeconds}});
    }
    if (a == "StartControllerCapture") {
        const int device = static_cast<int>(js::integer(p, "deviceId", -1));
        if (device < 0 || std::none_of(controllers_.begin(), controllers_.end(), [&](const auto& item) { return item.first == device; }))
            return reply(c, AckStatus::Rejected, "Select a connected controller first. Refresh the controller list if needed.");
        stopControllerCapture("stopped");
        stopAxisCapture("stopped");
        services_.mapTestInput(""); testDefinition_.clear();
        if (!services_.captureControllerInputs(device, ++controllerCaptureGeneration_)) return reply(c, AckStatus::Rejected, "Controller listening is unavailable. Load a flight and try again.");
        for (const auto& e : router_.releaseAll()) coord_.onAction(e, now);
        gestures_.clear(); coord_.cancelMouseDrag(); services_.setNativeMouseEnabled(false);
        controllerCaptureDevice_ = device; controllerCaptureButton_ = controllerCaptureHat_ = -1;
        controllerCaptureDirection_.clear();
        controllerCaptureRequester_ = c.uiInstanceId;
        controllerCaptureId_ = js::str(p, "captureId").substr(0, 120);
        controllerCaptureUntil_ = now + 20; controllerCapturePoll_ = now + 2;
        diag("controller capture listening device=" + std::to_string(device));
        emitNow("ControllerCaptureStatus", {{"state", "listening"}, {"deviceId", device}, {"captureId", controllerCaptureId_}}, c.uiInstanceId);
        return reply(c, AckStatus::Accepted, {}, {{"seconds", 20}, {"buttonCount", 32}, {"hatCount", 1}});
    }
    if (a == "StartAxisCapture") {
        const int device = static_cast<int>(js::integer(p, "deviceId", -1));
        const std::string function = js::str(p, "function");
        if (!profiles::parseGamepadFunction(function)) return reply(c, AckStatus::Rejected, "Choose a drone motion to assign.");
        if (device < 0 || std::none_of(controllers_.begin(), controllers_.end(), [&](const auto& item) { return item.first == device; }))
            return reply(c, AckStatus::Rejected, "Select a connected controller first. Refresh the controller list if needed.");
        stopAxisCapture("stopped");
        stopControllerCapture("stopped");
        if (!services_.captureControllerAxes(device, ++axisCaptureGeneration_))
            return reply(c, AckStatus::Rejected, "Controller listening is unavailable. Load a flight and try again.");
        axisListener_.start();
        axisCaptureDevice_ = device;
        axisCaptureFunction_ = function;
        axisCaptureRequester_ = c.uiInstanceId;
        axisCaptureId_ = js::str(p, "captureId").substr(0, 120);
        axisCaptureUntil_ = now + kAxisCaptureSeconds;
        diag("axis capture listening device=" + std::to_string(device) + " function=" + function);
        emitNow("AxisCaptureStatus", {{"state", "listening"}, {"deviceId", device}, {"captureId", axisCaptureId_}}, c.uiInstanceId);
        return reply(c, AckStatus::Accepted, {}, {{"seconds", kAxisCaptureSeconds}});
    }
    if (a == "StopAxisCapture") {
        if (axisCaptureRequester_.empty() || axisCaptureRequester_ == c.uiInstanceId) stopAxisCapture("stopped");
        return reply(c, AckStatus::Completed);
    }
    if (a == "StopControllerCapture") {
        if (controllerCaptureRequester_.empty() || controllerCaptureRequester_ == c.uiInstanceId) stopControllerCapture("stopped");
        services_.mapTestInput(""); testDefinition_.clear();
        return reply(c, AckStatus::Completed);
    }
    if (a == "RelaySurface") {
        emitNow("SurfaceRequest", {{"target", js::str(p, "target", "main")}, {"op", js::str(p, "op", "expand")},
                                  {"cameraId", js::str(p, "cameraId")}, {"origin", c.uiInstanceId}});
        return reply(c, AckStatus::Completed);
    }
    if (a == "PanelDiagnostics") {
        diag("panel " + js::str(p, "surface").substr(0, 12) +
             " active=" + (js::boolean(p, "active", false) ? "1" : "0") +
             " visible=" + (js::boolean(p, "visible", false) ? "1" : "0") +
             " viewport=" + std::to_string(js::integer(p, "width", 0)) + "x" + std::to_string(js::integer(p, "height", 0)) +
             " hit=" + std::to_string(js::num(p, "left", 0)) + "," + std::to_string(js::num(p, "right", 0)) + "," +
             std::to_string(js::num(p, "top", 0)) + "," + std::to_string(js::num(p, "bottom", 0)));
        reply(c, AckStatus::Completed);
        return;
    }
    if (a == "GetDiagnostics") {
        std::string text = "FS Camera Studio " + appVersion_ + "\nsimulator " + coord_.simVersion() + "\ncamera " +
                           toString(coord_.ownership()) + " (" + coord_.stateReason() + ")\n";
        for (const auto& l : diagnostics_) text += l + "\n";
        return reply(c, AckStatus::Completed, {}, {{"text", text}});
    }

    // Old panel versions cannot run visual probes or overwrite the automatic mapping.
    if (a == "QualificationStart" || a == "QualificationProbe" || a == "QualificationRestore" || a == "QualificationRecord")
        return reply(c, AckStatus::Rejected, "Camera directions are configured automatically. Update the panel to remove the old axis check.");
    if (a == "QualificationEnd") {
        coord_.setQualificationSession(false, now);
        return reply(c, AckStatus::Completed);
    }

    // Drafts and persistence ---------------------------------------------------------------------------------
    if (a == "UpdateDraft") {
        if (c.draftRevision >= 0 && c.draftRevision != working_.draftRevision) return reply(c, AckStatus::Rejected, "staleDraft");
        json applied;
        std::string err;
        const json before = working_.bindings;
        if (!applyOps(js::get(p, "ops"), applied, err)) return reply(c, AckStatus::Rejected, err);
        publishWorking(now, before != working_.bindings);
        reply(c, AckStatus::Completed, {}, {{"draftRevision", working_.draftRevision}});
        const bool pinned = js::boolean(js::object(working_.settings, "ui"), "miniPinned", false);
        const json& spots = js::get(js::object(working_.settings, "host"), "spottingSpots");
        // Preferences are saved at once, with or without a camera profile, and never with the other unsaved edits.
        if (pinned != js::boolean(js::object(repo_.committed().settings, "ui"), "miniPinned", false) ||
            spots != js::get(js::object(repo_.committed().settings, "host"), "spottingSpots")) {
            CommitRequest pref;
            json s = repo_.committed().settings;
            s["ui"]["miniPinned"] = pinned;
            s["host"]["spottingSpots"] = spots.is_array() ? spots : json::array();
            pref.settings = s;
            pref.navigation = navigation();
            commit(std::move(pref), {c.requestId, "preference", working_.draftRevision, nullptr, {}}, now);
        }
        emitNow("DraftChanged", {{"draftRevision", working_.draftRevision},
                                 {"dirty", {{"profile", working_.dirtyProfile}, {"aircraftProfile", aircraftDirty()}, {"airport", airportDirty()}, {"settings", working_.dirtySettings}, {"bindings", working_.dirtyBindings}}},
                                 {"ops", applied},
                                 {"origin", c.uiInstanceId}});
        return;
    }
    if (a == "RevertChanges") {
        if (pendingCommit_) return reply(c, AckStatus::Rejected, "A save is in progress.");
        const auto& st = repo_.committed();
        const json committed = working_.profile.is_object() ? committedProfile(js::str(working_.profile, "profileId")) : json(nullptr);
        working_.profile = committed;
        airportDrafts_.clear(); refreshAirports(now);
        working_.settings = st.settings;
        working_.bindings = st.bindings;
        working_.draftRevision++;
        recomputeDirty();
        if (!selection_.empty()) {
            bool exists = false;
            for (const auto& cam : js::array(working_.profile, "cameras")) exists = exists || js::str(cam, "id") == selection_;
            if (!exists) selection_ = selectionFallback();
        }
        publishWorking(now, true);
        reply(c, AckStatus::Completed);
        broadcastSnapshot();
        return;
    }
    if (a == "CommitChanges") {
        if (!working_.profile.is_object() && !working_.dirtyProfile && !working_.dirtySettings && !working_.dirtyBindings)
            return reply(c, AckStatus::Rejected, "There is nothing to save.");
        CommitRequest req;
        if (aircraftDirty()) req.upsertProfiles.push_back(working_.profile);
        for(const auto& [code,doc]:airportDrafts_)if(!transientAirports_.count(code)&&withoutRevision(doc)!=withoutRevision(committedProfile(js::str(doc,"profileId"))))req.upsertProfiles.push_back(doc);
        req.settings = working_.settings;
        req.bindings = working_.bindings;
        req.navigation = navigation();
        req.backup = js::boolean(p, "backup", true);
        req.requestId = c.uiInstanceId + ":" + c.requestId;
        PendingCommit pc{c.requestId, "save", working_.draftRevision, nullptr, {}};
        reply(c, AckStatus::Pending, {}, {{"revisions", {{"draft", working_.draftRevision}}}});
        commit(std::move(req), std::move(pc), now);
        return;
    }
    if (a == "OpenProfile") {
        const std::string id = js::str(p, "profileId");
        if (!repo_.committed().profiles.count(id)) return reply(c, AckStatus::Rejected, "That profile does not exist.");
        if (pendingCommit_) return reply(c, AckStatus::Rejected, "A save is in progress.");
        if (aircraftDirty() && !js::boolean(p, "discard", false)) return reply(c, AckStatus::Rejected, "unsavedChanges");
        if(js::str(committedProfile(id),"scope")=="airport")return reply(c,AckStatus::Rejected,"Choose this airport from Nearby airports.");
        openProfile(id, now);
        reply(c, AckStatus::Completed);
        broadcastSnapshot();
        return;
    }
    if (a == "CreateProfile") {
        const std::string name = js::str(p, "name");
        if (name.empty() || name.size() > 60) return reply(c, AckStatus::Rejected, "Enter a name of 1-60 characters.");
        if (pendingCommit_) return reply(c, AckStatus::Rejected, "A save is in progress.");
        const bool bindToAircraft = js::boolean(p, "forAircraft", false);
        if (bindToAircraft && aircraftModelKey_.empty())
            return reply(c, AckStatus::Rejected, "Load an aircraft in the simulator first.");
        const std::string expectedAircraft = js::str(p, "expectedAircraftModelKey");
        if (bindToAircraft && !expectedAircraft.empty() && expectedAircraft != aircraftModelKey_)
            return reply(c, AckStatus::Rejected, "The aircraft changed. Choose the profile for the current aircraft again.");
        // Older panels send copyOf for Save as New. Include the open draft in
        // that case, rather than silently creating a starter profile.
        const std::string copyOf = js::str(p, "copyOf");
        const std::string from = js::str(p, "from", copyOf.empty() ? "starter" :
            (copyOf == js::str(working_.profile, "profileId") ? "working" : "profile"));
        json doc;
        if (from == "working") {
            if (!working_.profile.is_object()) return reply(c, AckStatus::Rejected, "Open a profile first.");
            doc = working_.profile;
        } else if (from == "profile") {
            doc = committedProfile(js::str(p, "profileId", copyOf));
            if (!doc.is_object()) return reply(c, AckStatus::Rejected, "That profile does not exist.");
        } else if (from == "generated") {
            if (!bindToAircraft || expectedAircraft.empty() ||
                js::str(p, "expectedVariantKey") != coord_.aircraft().variantKey)
                return reply(c, AckStatus::Rejected, "The aircraft changed. Generate views again.");
            doc = profiles::makeStarterProfile(name, aircraftModelKey_, aircraftTitle_);
            doc["categories"] = js::get(p, "categories");
            doc["cameras"] = js::get(p, "cameras");
            doc["defaultCameraId"] = js::str(p, "defaultCameraId");
            if (const auto ref = PilotCalibration::vector(js::get(p,"factoryPilotFRD")))
                doc["calibration"]["factoryPilotFRD"] = {ref->x,ref->y,ref->z};
            for (const auto& camera : js::array(doc, "cameras")) {
                const auto mode = js::str(camera, "mode");
                if (mode != "aircraftCockpit" && mode != "aircraftExterior")
                    return reply(c, AckStatus::Rejected, "Only aircraft views can be generated.");
            }
        } else if (from == "starter") {
            const bool forAircraft = js::boolean(p, "forAircraft", true) && !aircraftModelKey_.empty();
            doc = forAircraft && profiles::isA320(aircraftModelKey_, aircraftTitle_)
                      ? profiles::makeA320Profile(aircraftModelKey_, aircraftTitle_)
                      : profiles::makeStarterProfile(name, forAircraft ? aircraftModelKey_ : "", forAircraft ? aircraftTitle_ : "");
        } else return reply(c, AckStatus::Rejected, "Choose a valid profile source.");
        if (from != "starter") {
            if (js::str(doc,"scope")=="airport") return reply(c,AckStatus::Rejected,"Airport cameras are shared globally and cannot be copied into an aircraft profile.");
            if ((from=="working" || from=="profile") && !js::has(js::object(doc,"calibration"),"factoryPilotFRD")) {
                if (const auto ref=PilotCalibration::legacyPilot(js::object(doc,"aircraftMatch")))
                    doc["calibration"]["factoryPilotFRD"]={ref->x,ref->y,ref->z};
                else if (js::has(js::object(js::object(repo_.committed().navigation,"airlinerLibrary"),"types"),js::str(doc,"profileId").c_str()))
                    doc["calibration"]["factoryPilotFRD"]={0,0,0};
            }
            const auto validation = profiles::validateProfile(doc);
            if (!validation.ok() || validation.readOnly)
                return reply(c, AckStatus::Rejected, validation.readOnly ? "This profile needs a newer version of Camera Studio before it can be copied." : validation.summary());
            profiles::reassignIds(doc);
        }
        doc["name"] = name;
        if (bindToAircraft)
            doc["aircraftMatch"] = {{"strategy", "aircraftPath"}, {"modelKey", aircraftModelKey_}, {"variantKey", nullptr},
                                    {"displayName", aircraftTitle_.empty() ? json(aircraftModelKey_) : json(aircraftTitle_)}, {"confirmed", false}};
        if (from == "generated" && !coord_.aircraft().variantKey.empty())
            doc["aircraftMatch"]["variantKey"] = coord_.aircraft().variantKey;
        if (from != "working" && aircraftDirty() && !js::boolean(p, "discard", false))
            return reply(c, AckStatus::Rejected, "unsavedChanges");
        CommitRequest req;
        req.upsertProfiles.push_back(doc);
        req.navigation = navigation();
        (*req.navigation)["lastProfileId"] = js::get(doc, "profileId");
        if (bindToAircraft) (*req.navigation)["lastByModel"][aircraftModelKey_] = js::get(doc, "profileId");
        req.requestId = c.uiInstanceId + ":" + c.requestId;
        PendingCommit pc{c.requestId, "create", working_.draftRevision, nullptr, js::str(doc, "profileId")};
        if (from == "generated") pc.report = {{"generated", true}};
        reply(c, AckStatus::Pending, {}, {{"profileId", js::str(doc, "profileId")}});
        commit(std::move(req), std::move(pc), now);
        return;
    }
    if (a == "DeleteProfile") {
        const std::string id = js::str(p, "profileId");
        if (working_.profile.is_object() && js::str(working_.profile, "profileId") == id)
            return reply(c, AckStatus::Rejected, "This profile is open. Open another profile before deleting it.");
        if (!repo_.committed().profiles.count(id)) return reply(c, AckStatus::Rejected, "That profile does not exist.");
        CommitRequest req;
        req.removeProfiles.push_back(id);
        lastCamera_.erase(id);
        req.navigation = navigation();
        req.requestId = c.uiInstanceId + ":" + c.requestId;
        reply(c, AckStatus::Pending);
        commit(std::move(req), {c.requestId, "delete", working_.draftRevision, nullptr, {}}, now);
        return;
    }
    if (a == "BindProfileToAircraft") {
        if (aircraftModelKey_.empty()) return reply(c, AckStatus::Rejected, "Load an aircraft in the simulator first.");
        const std::string id = js::str(p, "profileId");
        json doc = committedProfile(id);
        if (!doc.is_object()) return reply(c, AckStatus::Rejected, "That profile does not exist.");
        if(js::str(doc,"scope")=="airport")return reply(c,AckStatus::Rejected,"Airport cameras are shared by every aircraft and cannot be bound to one aircraft.");
        const json match{{"strategy", "userConfirmedModelVariant"}, {"modelKey", aircraftModelKey_}, {"variantKey", nullptr},
                         {"displayName", aircraftTitle_.empty() ? json(aircraftModelKey_) : json(aircraftTitle_)}, {"confirmed", true}};
        doc["aircraftMatch"] = match;
        CommitRequest req;
        req.upsertProfiles.push_back(doc);
        req.navigation = navigation();
        req.requestId = c.uiInstanceId + ":" + c.requestId;
        reply(c, AckStatus::Pending);
        commit(std::move(req), {c.requestId, "bind", working_.draftRevision, nullptr, id}, now);
        return;
    }
    if (a == "ListBackups") {
        json list = json::array();
        const std::string id = working_.profile.is_object() ? js::str(working_.profile, "profileId") : "";
        if (auto it = repo_.committed().profiles.find(id); it != repo_.committed().profiles.end())
            for (const auto& b : it->second.backups)
                list.push_back({{"revision", js::get(b, "revision")}, {"name", js::get(b, "name")}, {"cameraCount", js::array(b, "cameras").size()}});
        return reply(c, AckStatus::Completed, {}, {{"backups", list}});
    }
    if (a == "LoadBackup") {
        const std::string id = working_.profile.is_object() ? js::str(working_.profile, "profileId") : "";
        auto it = repo_.committed().profiles.find(id);
        if (it == repo_.committed().profiles.end()) return reply(c, AckStatus::Rejected, "Open a profile first.");
        const auto rev = js::integer(p, "revision", -1);
        for (const auto& b : it->second.backups)
            if (js::integer(b, "revision", -2) == rev) {
                working_.profile = b;
                working_.draftRevision++;
                recomputeDirty();
                if (!selection_.empty() && !profiles::toSnapshot(working_.profile).camera(selection_)) selection_ = selectionFallback();
                publishWorking(now, false);
                reply(c, AckStatus::Completed, {}, {{"note", "Backup loaded. Save changes to keep it."}});
                broadcastSnapshot();
                return;
            }
        return reply(c, AckStatus::Rejected, "That backup is no longer available.");
    }
    if (a == "ExportProfile") {
        const std::string id = js::str(p, "profileId");
        const bool isWorking = working_.profile.is_object() && js::str(working_.profile, "profileId") == id;
        const bool useWorking = isWorking && js::boolean(p, "working", aircraftDirty());
        json doc = useWorking ? working_.profile : committedProfile(id);
        if (!doc.is_object()) return reply(c, AckStatus::Rejected, "That profile does not exist.");
        return reply(c, AckStatus::Completed, {},
                     {{"code", profiles::exportProfileCode(doc, useWorking && aircraftDirty())},
                      {"label", useWorking && aircraftDirty() ? "working copy" : "saved"},
                      {"path", nullptr}});
    }
    if (a == "ListImportFiles") {
        storage_.listImportFiles([this, c](std::vector<std::string> names, std::string error) {
            json files = json::array();
            for (const auto& name : names) if (profiles::validProfileImportFilename(name)) files.push_back(name);
            storage_.listXCameraFiles([this, c, files, error](std::vector<profiles::xcamera::File> found) {
                json xcamera = json::array();
                for (const auto& f : found)
                    xcamera.push_back({{"id", f.id}, {"label", f.label}, {"aircraft", f.aircraft}, {"source", f.source},
                                       {"loadedAircraft", f.loadedAircraft}});
                reply(c, AckStatus::Completed, {}, {{"files", files}, {"error", error}, {"folder", storage_.importFolderLabel()},
                    {"xcamera", xcamera}, {"nativePicker", false}, {"openFolder", false}});
            });
        });
        return;
    }
    if (a == "ImportXCameraFile") {
        const auto id = js::str(p, "id");
        if (id.empty() || id.size() > 64) return reply(c, AckStatus::Rejected, "Choose an X-Camera file from the list.");
        storage_.readXCameraFile(id, [this, c](std::optional<profiles::xcamera::Source> source, std::string error) {
            if (!source)
                return reply(c, AckStatus::Rejected, error.empty() ? "That X-Camera file could not be read. Refresh and choose it again." : error);
            // The loaded aircraft's own name reads better than its folder.
            if (!aircraftTitle_.empty() && source->modelKey == aircraftModelKey_) source->displayName = aircraftTitle_;
            std::string err;
            auto report = profiles::importXCamera(*source, &err);
            if (!report) return reply(c, AckStatus::Rejected, err);
            commitImport(c, std::move(*report), "xcamera", now_);
        });
        return;
    }
    if (a == "ImportProfileFile") {
        const auto name = js::str(p, "filename");
        if (!profiles::validProfileImportFilename(name)) return reply(c, AckStatus::Rejected, "Choose a JSON profile from the imports folder.");
        storage_.readFile(std::string(profiles::kProfileImportFolder) + name,
            [this, c](std::optional<std::string> bytes) {
                if (!bytes) return reply(c, AckStatus::Rejected, "That profile file is missing or could not be read. Refresh and choose it again.");
                if (bytes->size() >= 3 && bytes->compare(0, 3, "\xEF\xBB\xBF") == 0) bytes->erase(0, 3);
                importProfileCode(c, *bytes, now_);
            });
        return;
    }
    if (a == "ImportProfile") {
        importProfileCode(c, js::str(p, "code"), now);
        return;
    }
    reply(c, AckStatus::Rejected, "unknownAction");
}

void ModuleApp::importProfileCode(const protocol::Command& c, const std::string& code, double now) {
    std::string err;
    auto report = profiles::importProfileCode(code, &err);
    if (!report) return reply(c, AckStatus::Rejected, err);
    commitImport(c, std::move(*report), "profile", now);
}

void ModuleApp::commitImport(const protocol::Command& c, profiles::ImportReport report, const char* source, double now) {
    json rep{{"cameraCount", report.cameraCount},
             {"unsupportedCount", report.unsupportedCount},
             {"notes", report.notes},
             {"source", source},
             {"name", js::get(report.profile, "name")},
             {"aircraft", js::get(js::object(report.profile, "aircraftMatch"), "displayName")},
             {"matchesLoadedAircraft", !aircraftModelKey_.empty() &&
                                           js::str(js::object(report.profile, "aircraftMatch"), "modelKey") == aircraftModelKey_}};
    CommitRequest req;
    req.upsertProfiles.push_back(report.profile);
    req.navigation = navigation();
    req.requestId = c.uiInstanceId + ":" + c.requestId;
    reply(c, AckStatus::Pending, {}, {{"report", rep}, {"profileId", js::get(report.profile, "profileId")}});
    commit(std::move(req), {c.requestId, "import", working_.draftRevision, rep, {}}, now);
}

// ---------------------------------------------------------------------------------------------------------------
// Coordinator events

void ModuleApp::onCoordinatorEvent(const std::string& name, json payload) {
    if (spottingEvent(name, payload)) return;
    if (name == "SaveViewsRequested") { saveViewsRequested_=true; return; }
    if (name == "AirportAutoToggleRequested") { setAirportAuto(!airportAuto_,now_); return; }
    if (name == "CinematicToggleRequested") { setCinematic(!cinematicOn_, now_); return; }
    if (name == "PanicReleased") {
        // A panic must not hand the camera straight back: switching off Auto switch only clears module state.
        payload["airportAutoStopped"] = airportAuto_;
        if (airportAuto_) setAirportAuto(false, now_);
        cinematicPanic(payload, now_);
        diag("panic release: " + js::dump(payload));
    }
    if (name == "HeadTrackingToggleRequested") {
        json settings=working_.settings;
        settings["host"]["globalHeadTrackingEnabled"]=js::boolean(payload,"enabled",false);
        json applied; std::string err;
        if(applyOps(json::array({{{"op","setSettings"},{"settings",settings}}}),applied,err)) {
            publishWorking(now_,false);
            emitNow("DraftChanged",{{"draftRevision",working_.draftRevision},{"dirty",{{"profile",working_.dirtyProfile},{"aircraftProfile",aircraftDirty()},{"airport",airportDirty()},{"settings",working_.dirtySettings},{"bindings",working_.dirtyBindings}}},{"ops",applied},{"origin","module"}});
        }
        return;
    }
    if (name == "MouseInputDiagnostic") { diag("mouse " + js::dump(payload)); return; }
    if (name == "ConnectionChanged") {
        diag("session " + js::dump(payload));
        emitState("SessionChanged", {{"moduleBootId", bootId_},
                                     {"sessionEpoch", coord_.epoch()},
                                     {"session", !js::boolean(payload, "simConnected", false) ? "Discovering" : coord_.aircraft().known() ? "Ready" : "Discovering"},
                                     {"simVersion", js::get(payload, "simVersion")},
                                     {"reason", js::get(payload, "reason")}});
        return;
    }
    if (name == "AircraftChanged") {
        pilotChanged_ = true;
        const std::string key = js::str(payload, "modelKey");
        aircraftTitle_ = js::str(payload, "title");
        if (key != aircraftModelKey_) {
            aircraftModelKey_ = key;
            for (const auto& e : router_.releaseAll()) coord_.onAction(e, now_);
        }
        const auto geometry=js::get(lastAircraft_,"geometry");
        lastAircraft_ = {{"title", js::get(payload, "title")}, {"modelKey", key.empty() ? json(nullptr) : json(key)},
                         {"variantKey",coord_.aircraft().variantKey}};
        if (!geometry.is_null()) lastAircraft_["geometry"]=geometry;
        resolveAircraft_ = true;  // handled in update(): never re-enter the coordinator from its own callback
        return;
    }
    if (name == "TemporaryLookBaked") {
        // Composed view becomes part of the active camera's draft (design 2.0 §4.2 "Update from current view").
        const std::string id = js::str(payload, "cameraId");
        const auto display=combinedProfile();
        for (const auto& cam : js::array(display, "cameras"))
            if (js::str(cam, "id") == id) {
                json updated = cam;
                updated["positionMetersFRD"] = js::get(payload, "positionMetersFRD");
                // Saving an inherited height without a vertical adjustment must not
                // freeze it as a per-camera override just because globals changed.
                const auto& height=js::object(cam,"airportHeight");
                const auto& oldPosition=js::array(cam,"positionMetersFRD");
                auto& newPosition=updated["positionMetersFRD"];
                if(js::str(cam,"mode")=="airport"&&!height.empty()&&oldPosition.size()==3&&newPosition.is_array()&&newPosition.size()==3) {
                    const auto category=js::str(height,"category");
                    const double inherited=js::num(js::object(js::object(working_.settings,"host"),"airportCategoryHeights"),category.c_str(),category=="tower"?35:3);
                    const double effective=js::num(js::object(cam,"airportOverrides"),"heightMeters",std::max(inherited,js::num(height,"minimumMeters",0)));
                    const double z=js::num(js::object(cam,"worldOrigin"),"altitude",0)-js::num(height,"baseAltitudeMeters",0)-effective;
                    if(newPosition[2].is_number()&&std::abs(newPosition[2].get<double>()-z)<1e-6)newPosition[2]=oldPosition[2];
                }
                updated["orientationCameraToAnchorXYZW"] = js::get(payload, "orientationCameraToAnchorXYZW");
                updated["projection"]["value"] = js::num(payload, "fovRad", 1.0);
                // Free cameras (drones) save a new world origin with the pose.
                if (js::str(cam, "mode") == "free" && js::get(payload, "worldOrigin").is_object()) updated["worldOrigin"] = js::get(payload, "worldOrigin");
                json applied;
                std::string err;
                if (applyOps(json::array({{{"op", "setCamera"}, {"camera", updated}}}), applied, err)) {
                    publishWorking(now_, false);
                    emitNow("DraftChanged", {{"draftRevision", working_.draftRevision},
                                             {"dirty", {{"profile", working_.dirtyProfile}, {"aircraftProfile", aircraftDirty()}, {"airport", airportDirty()}, {"settings", working_.dirtySettings}, {"bindings", working_.dirtyBindings}}},
                                             {"ops", applied},
                                             {"origin", "module"}});
                }
                break;
            }
        return;
    }
    if (name == "ViewCaptured") {
        emitNow(name, std::move(payload), captureRequester_);
        return;
    }
    if (name == "ActiveCameraChanged") {
        const std::string id = js::str(payload, "cameraId");
        if (!id.empty() && id != selection_) selectCamera(id);  // both surfaces follow the recalled view
    }
    if (name == "FaultRaised") diag("fault " + js::str(payload, "code") + ": " + js::str(payload, "message"));
    if (name == "OwnershipChanged") diag("camera " + js::str(payload, "state") + ": " + js::str(payload, "reason"));
    if (isStateEvent(name)) emitState(name, std::move(payload));
    else emitNow(name, std::move(payload));
}

// ---------------------------------------------------------------------------------------------------------------
// Working set

json ModuleApp::committedProfile(const std::string& profileId) const {
    auto it = repo_.committed().profiles.find(profileId);
    return it == repo_.committed().profiles.end() ? json(nullptr) : it->second.current;
}

json ModuleApp::profilesList() const {
    json list = json::array();
    const auto& types = js::object(js::object(repo_.committed().navigation, "airlinerLibrary"), "types");
    for (const auto& [id, rec] : repo_.committed().profiles) {
        const auto& d = rec.current;
        if(js::str(d,"scope")=="airport")continue;
        const json& m = js::object(d, "aircraftMatch");
        json copy = d;
        list.push_back({{"profileId", id},
                        {"name", js::get(d, "name")},
                        {"displayName", js::get(m, "displayName")},
                        {"modelKey", js::get(m, "modelKey")},
                        {"airlinerType", js::get(types, id.c_str())},
                        {"matchStrategy", js::str(m, "strategy", "none")},
                        {"cameraCount", js::array(d, "cameras").size()},
                        {"revision", js::get(d, "revision")},
                        {"readOnly", profiles::validateProfile(copy).readOnly}});
    }
    std::sort(list.begin(), list.end(), [](const json& x, const json& y) { return js::str(x, "name") < js::str(y, "name"); });
    return list;
}

json ModuleApp::navigation() const {
    json nav = repo_.committed().navigation.is_object() ? repo_.committed().navigation : json::object();
    nav["lastProfileId"] = working_.profile.is_object() ? js::get(working_.profile, "profileId") : json(nullptr);
    if (js::boolean(js::object(working_.settings, "ui"), "remember", true)) nav["lastCamera"] = lastCamera_;
    if (!aircraftModelKey_.empty() && working_.profile.is_object()) nav["lastByModel"][aircraftModelKey_] = js::get(working_.profile, "profileId");
    return nav;
}

void ModuleApp::selectCamera(const std::string& cameraId) {
    selection_ = cameraId;
    if (working_.profile.is_object()) lastCamera_[js::str(working_.profile, "profileId")] = cameraId;
    emitState("SelectionChanged", {{"profileId", coord_.profile() ? json(coord_.profile()->profileId) : json(nullptr)},
                                   {"cameraId", cameraId.empty() ? json(nullptr) : json(cameraId)}});
}

std::string ModuleApp::selectionFallback() const {
    if (!working_.profile.is_object()) return js::str(combinedProfile(),"defaultCameraId");
    return js::str(working_.profile, "defaultCameraId");
}

void ModuleApp::openProfile(const std::string& profileId, double now) {
    working_.profile = committedProfile(profileId);
    working_.open = working_.profile.is_object();
    working_.draftRevision++;
    recomputeDirty();
    std::string sel;
    if (js::boolean(js::object(working_.settings, "ui"), "remember", true)) sel = js::str(lastCamera_, profileId.c_str());
    if (sel.empty() || !profiles::toSnapshot(working_.profile).camera(sel)) sel = selectionFallback();
    publishWorking(now, false);
    selectCamera(sel);
}

bool ModuleApp::aircraftDirty() const {
    return working_.profile.is_object() && withoutRevision(working_.profile)!=withoutRevision(committedProfile(js::str(working_.profile,"profileId")));
}

void ModuleApp::recomputeDirty() {
    const auto& st = repo_.committed();
    const json committed = working_.profile.is_object() ? committedProfile(js::str(working_.profile, "profileId")) : json(nullptr);
    working_.dirtyProfile = (working_.profile.is_object() && withoutRevision(working_.profile) != withoutRevision(committed)) || airportDirty();
    working_.dirtySettings = withoutPreferences(working_.settings) != withoutPreferences(st.settings);
    working_.dirtyBindings = working_.bindings != st.bindings;
}

void ModuleApp::publishWorking(double now, bool bindingsChanged) {
    pilotChanged_ = true;
    json copy = combinedProfile();
    if (copy.is_object()) {
        auto runtimeProfile = profiles::toSnapshot(copy);
        // Airport-only libraries are global. Bind their runtime camera snapshot to
        // the loaded aircraft without changing the persisted airport identity.
        if (js::str(copy, "scope") == "airport") runtimeProfile.modelKey = coord_.aircraft().modelKey;
        if (runtimeProfile.modelKey.empty() && runtimeProfile.profileId == matchAirliner(repo_.committed(), coord_.aircraft()))
            runtimeProfile.modelKey = coord_.aircraft().modelKey;
        const auto variant = js::str(js::object(copy,"aircraftMatch"), "variantKey");
        if (!variant.empty() && variant != coord_.aircraft().variantKey) runtimeProfile.modelKey.clear();
        coord_.setProfile(std::move(runtimeProfile), now);
    } else {
        coord_.setProfile(std::nullopt, now);
    }
    const auto hostSettings = profiles::parseHostSettings(working_.settings);
    coord_.setSettings(hostSettings, now);
    coord_.setSavedSpottingSpots(profiles::normalizeSpottingSpots(js::get(js::object(working_.settings, "host"), "spottingSpots")));
    configureGamepad(hostSettings);
    if (bindingsChanged) {
        for (const auto& e : router_.releaseAll()) coord_.onAction(e, now);
        auto set = profiles::parseBindings(working_.bindings);
        const auto& definitions = router_.setBindings(set.bindings);
        const bool mapped = services_.mapInputs(definitions);
        diag("input mappings: " + std::to_string(definitions.size()) + (mapped ? " registered" : " failed"));
    }
}

bool ModuleApp::applyOps(const json& ops, json& applied, std::string& error) {
    if (!ops.is_array() || ops.empty() || ops.size() > 64) {
        error = "No changes were sent.";
        return false;
    }
    json profile = combinedProfile(), settings = working_.settings, bindings = working_.bindings;
    applied = json::array();
    for (const auto& op : ops) {
        const std::string kind = js::str(op, "op");
        if (kind == "setSettings") {
            settings = profiles::normalizeSettings(js::get(op, "settings"));
            applied.push_back({{"op", kind}, {"settings", settings}});
            continue;
        }
        if (kind == "setBindings") {
            const json& b = js::get(op, "bindings");
            auto parsed = profiles::parseBindings(b);
            if (!parsed.problems.empty()) {
                error = parsed.problems.front();
                return false;
            }
            bindings = b;
            applied.push_back({{"op", kind}, {"bindings", bindings}});
            continue;
        }
        if (!profile.is_object()) {
            error = "Open or create a profile first.";
            return false;
        }
        if (kind == "setCamera") {
            json cam = js::get(op, "camera");
            const std::string id = js::str(cam, "id");
            if (!cam.is_object() || !profiles::isUuid(id)) {
                error = "The camera has no valid ID.";
                return false;
            }
            bool replaced = false;
            for (auto& existing : profile["cameras"])
                if (js::str(existing, "id") == id) {
                    // Position controls and baked keyboard movement are explicit
                    // camera refinements. Preserve them when global heights change.
                    const auto& height=js::object(cam,"airportHeight");
                    const auto& before=js::array(existing,"positionMetersFRD");
                    const auto& after=js::array(cam,"positionMetersFRD");
                    if(js::str(cam,"mode")=="airport"&&!height.empty()&&height==js::object(existing,"airportHeight")&&
                       js::get(js::object(cam,"airportOverrides"),"heightMeters")==js::get(js::object(existing,"airportOverrides"),"heightMeters")&&
                       before.size()==3&&after.size()==3&&before[2].is_number()&&after[2].is_number()&&before[2]!=after[2]) {
                        cam["airportOverrides"]["heightMeters"]=js::num(js::object(cam,"worldOrigin"),"altitude",0)-js::num(height,"baseAltitudeMeters",0)-after[2].get<double>();
                    }
                    existing = cam;
                    replaced = true;
                }
            if (!replaced) {
                profile["cameras"].push_back(cam);
                for (auto& cat : profile["categories"])
                    if (js::str(cat, "id") == js::str(cam, "categoryId")) {
                        bool listed = false;
                        for (const auto& ref : js::array(cat, "cameraIds")) listed = listed || js::str(ref) == id;
                        if (!listed) cat["cameraIds"].push_back(id);
                    }
            }
        } else if (kind == "removeCamera") {
            const std::string id = js::str(op, "cameraId");
            auto& cams = profile["cameras"];
            cams.erase(std::remove_if(cams.begin(), cams.end(), [&](const json& c) { return js::str(c, "id") == id; }), cams.end());
            for (auto& cat : profile["categories"]) {
                if (!js::get(cat, "cameraIds").is_array()) continue;
                auto& ids = cat["cameraIds"];
                ids.erase(std::remove_if(ids.begin(), ids.end(), [&](const json& r) { return js::str(r) == id; }), ids.end());
            }
        } else if (kind == "setCategories") {
            const json& cats = js::get(op, "categories");
            if (!cats.is_array()) {
                error = "Categories must be a list.";
                return false;
            }
            profile["categories"] = cats;
            // Keep each camera's categoryId consistent with the list it now appears in.
            for (const auto& cat : cats)
                for (const auto& ref : js::array(cat, "cameraIds"))
                    for (auto& cam : profile["cameras"])
                        if (js::str(cam, "id") == js::str(ref)) cam["categoryId"] = js::get(cat, "id");
        } else if (kind == "setProfileFields") {
            for (const char* k : {"name", "defaultCameraId", "aircraftMatch"})
                if (js::has(op, k)) profile[k] = js::get(op, k);
        } else {
            error = "Unknown change '" + kind + "'.";
            return false;
        }
        applied.push_back(op);
    }
    if (profile.is_object()) {
        std::vector<std::string> beforeValidation;
        for(const auto& camera:js::array(profile,"cameras"))beforeValidation.push_back(js::str(camera,"id"));
        const auto categoriesBefore=js::array(profile,"categories").size();
        if(!validateCombined(profile,error))return false;
        // Profile upgrades can retire legacy walkaround cameras. Mirror those
        // removals to every panel, including the panel that generated the route.
        if(beforeValidation.size()!=js::array(profile,"cameras").size()||categoriesBefore!=js::array(profile,"categories").size()){
            for(const auto& id:beforeValidation){
                const auto& retained=js::array(profile,"cameras");
                if(std::none_of(retained.begin(),retained.end(),[&](const json& c){return js::str(c,"id")==id;}))
                    applied.push_back({{"op","removeCamera"},{"cameraId",id}});
            }
            applied.push_back({{"op","setCategories"},{"categories",profile["categories"]}});
            applied.push_back({{"op","setProfileFields"},{"defaultCameraId",profile["defaultCameraId"]}});
        }
        // Echo normalised camera objects (defaults filled) so every mirror converges on the same draft.
        for (auto& op : applied)
            if (js::str(op, "op") == "setCamera")
                for (const auto& cam : js::array(profile, "cameras"))
                    if (js::str(cam, "id") == js::str(js::get(op, "camera"), "id")) op["camera"] = cam;
    }
    splitCombined(std::move(profile));
    working_.settings = std::move(settings);
    working_.bindings = std::move(bindings);
    working_.draftRevision++;
    recomputeDirty();
    return true;
}

void ModuleApp::commit(CommitRequest req, PendingCommit pending, double now) {
    (void)now;
    if (pendingCommit_) {
        commitQueue_.emplace_back(std::move(req), std::move(pending));
        return;
    }
    pendingCommit_ = pending;
    // Snapshot of what this transaction publishes; later edits stay dirty.
    json profileAtRequest = nullptr;
    if(working_.profile.is_object())for(const auto& doc:req.upsertProfiles)
        if(js::str(doc,"profileId")==js::str(working_.profile,"profileId"))profileAtRequest=doc;
    const auto airportAtRequest=airportDrafts_;
    repo_.commit(std::move(req), [this, profileAtRequest, airportAtRequest](const CommitResult& r) {
        PendingCommit pc = *pendingCommit_;
        pendingCommit_.reset();
        if (r.status == CommitStatus::Committed) {
            if (pc.kind == "save" && working_.profile.is_object() && profileAtRequest.is_object()) {
                const json saved = committedProfile(js::str(profileAtRequest, "profileId"));
                // Edits made while the save was pending remain in the draft and stay dirty.
                if (withoutRevision(working_.profile) == withoutRevision(profileAtRequest)) working_.profile = saved;
                else working_.profile["revision"] = js::get(saved, "revision");
            }
            if (pc.kind == "bind" && working_.profile.is_object() && js::str(working_.profile, "profileId") == pc.openAfter) {
                working_.profile["aircraftMatch"] = js::get(committedProfile(pc.openAfter), "aircraftMatch");
            }
            if(pc.kind=="save" || pc.kind=="airport")for(auto& [code,doc]:airportDrafts_){if(pc.kind=="airport"&&code!=js::str(pc.report,"icao"))continue;auto it=airportAtRequest.find(code);if(it!=airportAtRequest.end()&&withoutRevision(doc)==withoutRevision(it->second)){auto saved=committedProfile(js::str(doc,"profileId"));if(saved.is_object())doc=saved;}}
            if(pc.kind=="airport") {
                const auto code=js::str(pc.report,"icao");
                transientAirports_.erase(code);  // a saved temporary set becomes a normal saved set
                // The loop above already replaces an unchanged draft with the verified
                // saved document. Never erase edits made while this commit was pending.
                if(!airportAtRequest.count(code))airportDrafts_.erase(code);
                refreshAirports(now_);
            }
            recomputeDirty();
            if (pc.kind == "qualification") coord_.refreshQualification();
            if (pc.kind == "create" && !pc.openAfter.empty()) {
                // Save as New carries the edits into the new profile; the old profile's draft is dropped.
                openProfile(pc.openAfter, now_);
            } else {
                publishWorking(now_, false);
            }
        }
        if (pc.kind == "preference") {
            if (!commitQueue_.empty()) {
                auto next = std::move(commitQueue_.front());
                commitQueue_.pop_front();
                commit(std::move(next.first), std::move(next.second), now_);
            }
            return;
        }
        json completed{{"requestId", pc.requestId},
                       {"kind", pc.kind},
                       {"status", r.status == CommitStatus::Committed ? "Committed" : "Failed"},
                       {"revisions", {{"draft", pc.draftRevision}, {"txn", r.txn}}},
                       {"message", r.message},
                       {"report", pc.report}};
        if (pc.kind == "qualification") {
            completed["g01"] = js::boolean(pc.report, "g01", false);
            completed["g03"] = js::boolean(pc.report, "g03", false);
        }
        emitNow("CommitCompleted", std::move(completed));
        // A shortcut save broadcasts its completion, but only one live panel speaks.
        // Never acknowledge success before the storage transaction commits.
        if (r.status == CommitStatus::Committed && pc.kind == "save" && pc.requestId.rfind("save-views-", 0) == 0) {
            std::string speaker;
            int best = -1;
            for (const auto& [id, instance] : instances_) {
                if (instance.lapsed) continue;
                const int score = (instance.visible ? 2 : 0) + (instance.surface == "main" ? 1 : 0);
                if (score > best) { best = score; speaker = id; }
            }
            if (!speaker.empty()) emitNow("CamerasSaved", {{"requestId", pc.requestId}}, speaker);
        }
        if (r.status == CommitStatus::Committed) {
            if (pc.kind == "create" || pc.kind == "bind" || pc.kind == "import" || pc.kind == "delete" || pc.kind == "airport") {
                resolveAircraft_ = resolveAircraft_ || pc.kind == "bind" || js::boolean(pc.report, "generated", false);
                broadcastSnapshot();
            } else {
                emitNow("DraftChanged", {{"draftRevision", working_.draftRevision},
                                         {"dirty", {{"profile", working_.dirtyProfile}, {"aircraftProfile", aircraftDirty()}, {"airport", airportDirty()}, {"settings", working_.dirtySettings}, {"bindings", working_.dirtyBindings}}},
                                         {"ops", json::array()},
                                         {"origin", "module"}});
                emitState("ProfilesChanged", {{"profiles", profilesList()}});
            }
        } else {
            diag("save failed: " + r.message);
        }
        if (!commitQueue_.empty()) {
            auto next = std::move(commitQueue_.front());
            commitQueue_.pop_front();
            commit(std::move(next.first), std::move(next.second), now_);
        }
    });
}

void ModuleApp::updatePilotCalibration(double now) {
    using State = PilotCalibration::State;
    const auto* p = coord_.profile();
    const bool xp = coord_.simVersion().starts_with("X-Plane");
    if (pilotChanged_ || pilotEpoch_ != coord_.epoch()) {
        pilotChanged_ = false;
        const auto& ac = coord_.aircraft();
        std::string key;
        factoryPilot_.reset();
        if (p && !p->readOnly && ac.known() && p->modelKey == ac.modelKey &&
            js::str(working_.profile,"scope") != "airport" && js::str(working_.profile,"profileId") == p->profileId) {
            const auto& match = js::object(working_.profile,"aircraftMatch");
            const auto& cal = js::object(working_.profile,"calibration");
            const auto& types = js::object(js::object(repo_.committed().navigation,"airlinerLibrary"),"types");
            if (p->pilotRelative || js::has(types,p->profileId.c_str())) factoryPilot_ = core::Vec3{};
            else if (auto ref = PilotCalibration::vector(js::get(cal,"factoryPilotFRD"))) factoryPilot_ = ref;
            else factoryPilot_ = PilotCalibration::legacyPilot(match);
            // A manual SDK-frame profile without a known reference already has
            // absolute positions. A guessed offset would move the user's views.
            if (xp || factoryPilot_) {
                key = js::dump(json::array({xp ? "xp-body" : "msfs-eye",ac.modelKey,ac.variantKey,p->profileId,
                    js::array(match,"titles").empty() ? "" : ac.title}));
            }
        }
        if (pilotEpoch_ != coord_.epoch() || key != pilot_.identity) {
            pilotEpoch_ = coord_.epoch();
            coord_.setPilotOffset(std::nullopt);
            pilot_.begin(storage_,std::move(key),now);
            viewCalibration_.begin(storage_,coord_,pilot_.identity,now);
            viewCalibration_.setFactoryPilot(factoryPilot_.value_or(core::Vec3{}));
        }
    }
    const bool passive = simRunning_ && coord_.ownership()==Ownership::Observing && !coord_.gameControlled() &&
                         !coord_.qualificationSession() && camera_.isOpen();
    if (pilot_.state==State::Waiting) {
        if (!passive) pilot_.pause();
        else if (xp) {
            if (const auto body=PilotCalibration::acfBody(js::object(lastAircraft_,"geometry")))
                pilot_.save(storage_,*body);
        } else pilot_.observe(storage_,camera_,now);
    }
    if (!pilot_.applied && pilot_.origin && passive) {
        if (xp) camera_.setAircraftEyepoint(*pilot_.origin);
        else if (factoryPilot_) {
            core::CameraPose reference;
            reference.positionFRD = *factoryPilot_;
            const auto nominal = toSdk(reference,coord_.qualificationState().contract,Referential::Eyepoint);
            const auto delta = *pilot_.origin - core::Vec3{nominal.x,nominal.y,nominal.z};
            // Ignore sub-millimetre simulation noise in an already fitted set.
            coord_.setPilotOffset(delta.length()<.001 ? core::Vec3{} : delta);
        }
        pilot_.applied = true;
    }
    const char* status = "";
    switch (pilot_.state) {
        case State::Idle: break;
        case State::Loading: status="Checking pilot calibration"; break;
        case State::Waiting: status=xp ? "Waiting for aircraft eyepoint" : "Waiting for the default forward Pilot view"; break;
        case State::Saving: status="Saving pilot calibration"; break;
        case State::Saved: status="Pilot calibration saved"; break;
        case State::Restored: status="Using saved pilot calibration"; break;
        case State::Temporary: status="Pilot calibration is temporary. Storage verification failed."; break;
    }
    if (pilot_.origin && !pilot_.applied) status="Pilot calibration ready on release";
    viewCalibration_.tick(storage_,coord_,camera_,pilot_,js::object(lastAircraft_,"geometry"),
                          simRunning_ && !paused_ && !pendingCommit_ && !working_.dirtyProfile,now);
    const bool canRepeat=pilot_.applied && pilot_.state!=State::Saving && !viewCalibration_.running();
    if ((*status || js::has(lastAircraft_,"pilotCalibration")) && (js::get(lastAircraft_,"pilotCalibration") != status ||
        js::get(lastAircraft_,"viewCalibration") != viewCalibration_.status() ||
        js::boolean(lastAircraft_,"calibratingViews",false)!=viewCalibration_.running() ||
        js::boolean(lastAircraft_,"canRecalibrate",false)!=canRepeat)) {
        lastAircraft_["pilotCalibration"] = status;
        lastAircraft_["viewCalibration"] = viewCalibration_.status();
        lastAircraft_["calibratingViews"] = viewCalibration_.running();
        lastAircraft_["canRecalibrate"] = canRepeat;
        emitState("AircraftChanged",lastAircraft_);
        if (pilot_.state!=State::Idle) diag(std::string("pilot alignment: ")+status+" "+viewCalibration_.status());
    }
}

void ModuleApp::resolveAircraftProfile(double now) {
    json reason = nullptr, match = nullptr;
    if (aircraftModelKey_.empty()) {
        lastAircraft_["matchProfileId"] = nullptr;
        lastAircraft_["matchReason"] = nullptr;
        emitState("AircraftChanged", lastAircraft_);
        return;
    }
    const auto& st = repo_.committed();
    const std::string preferred = js::str(js::object(st.navigation, "lastByModel"), aircraftModelKey_.c_str());
    const bool fleetOnly = !js::object(st.navigation, "airlinerLibrary").empty();
    if (!fleetOnly && profiles::isA320(aircraftModelKey_, aircraftTitle_) && !aircraftDirty() && !pendingCommit_) {
        // A saved user profile takes precedence. Never install over or reopen it with starter poses.
        bool hasModelProfile = false;
        for (const auto& [id, rec] : st.profiles)
            if (js::str(js::object(rec.current, "aircraftMatch"), "modelKey") == aircraftModelKey_) hasModelProfile = true;
        if (!hasModelProfile && defaultProfileAttempts_.insert(aircraftModelKey_).second) {
            json doc = profiles::makeA320Profile(aircraftModelKey_, aircraftTitle_);
            const auto id = js::str(doc, "profileId");
            CommitRequest req;
            req.upsertProfiles.push_back(doc);
            req.navigation = navigation();
            (*req.navigation)["lastProfileId"] = id;
            (*req.navigation)["lastByModel"][aircraftModelKey_] = id;
            req.requestId = "builtin:a320-eyepoint-v1:" + aircraftModelKey_;
            diag("installing A320 starter: 12 pilot-eyepoint cockpit views");
            commit(std::move(req), {"builtin-a320", "create", working_.draftRevision, nullptr, id}, now);
            resolveAircraft_ = true;
            return;
        }
    }
    if (!fleetOnly && profiles::isC172(aircraftModelKey_, aircraftTitle_) && !aircraftDirty() && !pendingCommit_) {
        // X-Plane's C172 has its own cockpit (and eyepoint): its own starter, beside any MSFS one already there.
        const bool xplane = coord_.simVersion().rfind("X-Plane", 0) == 0;
        const std::string templateId = xplane ? profiles::kC172XPlaneTemplate : profiles::kC172Template;
        bool installed = false;
        for (const auto& [id, rec] : st.profiles) {
            if (js::str(rec.current, "builtinTemplate") == templateId &&
                js::str(js::object(rec.current, "aircraftMatch"), "modelKey") == aircraftModelKey_) installed = true;
        }
        if (!installed && defaultProfileAttempts_.insert(aircraftModelKey_).second) {
            json doc = profiles::makeC172Profile(aircraftModelKey_, aircraftTitle_, xplane);
            const std::string id = js::str(doc, "profileId");
            CommitRequest req;
            req.upsertProfiles.push_back(doc);
            req.navigation = navigation();
            (*req.navigation)["lastProfileId"] = id;
            (*req.navigation)["lastByModel"][aircraftModelKey_] = id;
            req.requestId = "builtin:" + templateId + ":" + aircraftModelKey_;
            diag(xplane ? "installing X-Plane C172 starter: 14 cockpit and 8 exterior views" : "installing C172 default: 12 cockpit and 8 exterior views");
            commit(std::move(req), {"builtin-c172", "create", working_.draftRevision, nullptr, id}, now);
            resolveAircraft_ = true;
            return;
        }
    }
    std::string chosen;
    std::string strategy;
    int bestRank = -1;
    for (const auto& [id, rec] : st.profiles) {
        const json& m = js::object(rec.current, "aircraftMatch");
        if (js::str(m, "modelKey") != aircraftModelKey_) continue;
        // A single package may contain several fuselage lengths and cockpit origins.
        const auto variant = js::str(m, "variantKey");
        if (!variant.empty() && variant != coord_.aircraft().variantKey) continue;
        const int rank = (variant.empty() ? 0 : 2) + (id == preferred ? 1 : 0);
        if (rank > bestRank) {
            bestRank = rank;
            chosen = id;
            strategy = js::str(m, "strategy");
        }
    }
    if (chosen.empty() && fleetOnly) {
        chosen = matchAirliner(st, coord_.aircraft());
        strategy = "airlinerType";
    }
    const std::string openId = working_.profile.is_object() ? js::str(working_.profile, "profileId") : "";
    if (!chosen.empty()) {
        match = chosen;
        reason = strategy == "userConfirmedModelVariant" ? "Matched because you chose this profile for this aircraft"
                                                          : "Matched by the aircraft's package";
        if (strategy == "airlinerType") reason = "Matched by airliner type";
        if (strategy == "airlinerType" && !js::array(js::object(st.profiles.at(chosen).current, "aircraftMatch"), "titles").empty())
            reason = "Matched by aircraft title";
        if (chosen != openId) {
            if (!aircraftDirty() && !pendingCommit_) {
                openProfile(chosen, now);
                broadcastSnapshot();
            } else {
                reason = "A matching profile exists; save or discard the open changes to switch to it";
            }
        } else if (!coord_.profile() || coord_.profile()->modelKey != aircraftModelKey_) {
            // Aircraft/reconnect events clear the runtime snapshot, even when the editor already holds
            // the matching profile. Restore the working draft without reopening or losing unsaved edits.
            publishWorking(now, false);
            diag("restored matching profile to camera controller: " + chosen);
            broadcastSnapshot();
        }
    } else {
        reason = "No camera profile for this aircraft yet";
    }
    // A different variant can share the same package folder. Re-evaluate
    // compatibility even when the editor must keep an unsaved draft open.
    if (chosen != openId && coord_.profile() && coord_.profile()->profileId == openId)
        publishWorking(now, false);
    lastAircraft_["matchProfileId"] = match;
    lastAircraft_["matchReason"] = reason;
    emitState("AircraftChanged", lastAircraft_);
}

Qualification ModuleApp::qualification(const std::string& simVersion) const {
    return qualificationFor(js::object(repo_.committed().navigation, "qualification"), simVersion);
}

void ModuleApp::diag(const std::string& line) {
    char stamp[24];
    std::snprintf(stamp, sizeof(stamp), "%9.2f ", now_);
    diagnostics_.push_back(stamp + line.substr(0, 400));
    if (diagnostics_.size() > 300) diagnostics_.pop_front();
    diagDirty_ = true;
}

// Bounded diagnostics also go to \work so they can be read after a session (design 2.0 section 12.2: no raw key
// streams, no flight paths; only states, reasons and versions).
void ModuleApp::writeDiagnostics(double now) {
    if (!diagDirty_ || diagWriting_ || now - lastDiagWrite_ < 2.0) return;
    std::string text = "FS Camera Studio " + appVersion_ + " boot " + bootId_ + "\nsimulator " + coord_.simVersion() +
                       "\ncamera " + toString(coord_.ownership()) + " (" + coord_.stateReason() + ")\nblock: " +
                       coord_.blockReason() + "\n\n";
    for (const auto& l : diagnostics_) text += l + "\n";
    diagDirty_ = false;
    diagWriting_ = true;
    lastDiagWrite_ = now;
    storage_.writeFile(kDiagnosticsFile, std::move(text), [this](bool, std::string) { diagWriting_ = false; });
}

}  // namespace fscs::host
