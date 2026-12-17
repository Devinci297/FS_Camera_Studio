#include "test.hpp"
#include <cstdlib>
#include <fstream>
#include <set>
#include <algorithm>

#include "fake_backend.hpp"
#include "module_app.hpp"
#include "airport_fixture.hpp"
#include "fscs/profiles/json_util.hpp"

using namespace fscs::host;
using fscs::protocol::json;
namespace be = backend_event;
namespace js = fscs::js;

TEST_CASE("input: primary and secondary holds share lifetime and movement magnitude") {
    for (const auto* action : {"peekView", "moveUp", "moveFast"}) {
        json doc{{"schemaVersion",2},{"bindings",json::array({
            {{"action",action},{"viewId",1},{"slot","primary"},{"input",{{"kind","key"},{"definition","K"},{"label","K"}}}},
            {{"action",action},{"viewId",1},{"slot","secondary"},{"input",{{"kind","joystick"},{"deviceId",2},{"deviceName","Yoke"},{"definition","joystick:2:button:3"},{"label","Button 4"}}}}
        })}};
        const auto parsed=fscs::profiles::parseBindings(doc); CHECK(parsed.problems.empty()); CHECK_EQ(parsed.bindings.size(),std::size_t{2});
        InputRouter router; router.setBindings(parsed.bindings);
        const auto index=[&](const std::string& def){const auto& defs=router.definitions();return static_cast<std::size_t>(std::find(defs.begin(),defs.end(),def)-defs.begin());};
        auto down=router.onInput(index("K"),true,1); CHECK_EQ(down.size(),std::size_t{1});
        CHECK(router.onInput(index("joystick:2:button:3"),true,1).empty());
        if(std::string(action)=="moveUp") CHECK_NEAR(router.manualInput().moveUp,1,1e-9);
        CHECK(router.onInput(index("K"),false,0).empty());
        if(std::string(action)=="moveUp") CHECK_NEAR(router.manualInput().moveUp,1,1e-9);
        if(std::string(action)=="moveFast") CHECK(router.manualInput().fast);
        auto up=router.onInput(index("joystick:2:button:3"),false,0);CHECK_EQ(up.size(),std::size_t{1});CHECK_EQ(up[0].holdId,down[0].holdId);
        CHECK_NEAR(router.manualInput().moveUp,0,1e-9); CHECK(!router.manualInput().fast);
        router.onInput(index("K"),true,1);router.onInput(index("joystick:2:button:3"),true,1);
        CHECK_EQ(router.setTextFocus(true).size(),std::size_t{1});CHECK(router.releaseAll().empty());
        router.setTextFocus(false);CHECK(router.onInput(index("K"),true,1).empty());
        router.onInput(index("K"),false,0); router.onInput(index("joystick:2:button:3"),false,0);
        router.onInput(index("K"),true,1);router.onInput(index("joystick:2:button:3"),true,1);
        CHECK_EQ(router.releaseAll().size(),std::size_t{1});
    }
}

namespace {

struct ModuleRig {
    FakeBackend camera;
    FakeServices services;
    FakeStorage storage;
    ModuleApp app{camera, services, storage, "boot-0123456789", "0.1.0-test"};
    double t = 0;
    int req = 0;
    std::size_t seen = 0;

    ModuleRig() { app.start(t); }
    explicit ModuleRig(const std::map<std::string,std::string>& files) {
        storage.files = files;
        app.start(t);
    }

    // Messages to panels since the last call, reassembled.
    std::vector<json> drain() {
        fscs::protocol::Reassembler r;
        std::vector<json> out;
        for (; seen < services.sent.size(); ++seen)
            if (auto whole = r.feed(services.sent[seen], t)) out.push_back(js::parse(*whole));
        return out;
    }
    json lastEvent(const std::string& name) {
        json found;
        for (auto& m : drain())
            if (js::str(m, "type") == "event" && js::str(m, "name") == name) found = m;
        return found;
    }
    std::string panel(const std::string& action, json payload = json::object(), const std::string& instance = "main-1",
                      std::optional<std::int64_t> draftRevision = {}) {
        const std::string id = instance.substr(0, instance.find('-')) + "-" + std::to_string(++req);
        json msg{{"protocolVersion", 2},       {"requestId", id},     {"uiInstanceId", instance}, {"moduleBootId", app.bootId()},
                 {"sessionEpoch", app.coordinator().epoch()}, {"action", action}, {"payload", payload}};
        if (draftRevision) msg["draftRevision"] = *draftRevision;
        app.onEvent(be::CommBusMessage{msg.dump()}, t);
        return id;
    }
    json ackFor(const std::string& requestId) {
        for (auto& m : drain())
            if (js::str(m, "type") == "ack" && js::str(m, "requestId") == requestId) return m;
        return nullptr;
    }
    void frame(int n = 1) {
        for (int i = 0; i < n; ++i) {
            t += 1.0 / 60;
            app.update(t);
        }
    }
    void flight(const std::string& aircraftPath = "SimObjects\\Airplanes\\Asobo-C152\\aircraft.cfg",
                const std::string& simVersion = "1.8.16.0") {
        frame();
        app.onEvent(be::Connected{simVersion}, t);
        app.onEvent(be::AircraftLoaded{aircraftPath}, t);
        app.onEvent(be::CameraStatus{SdkAvailability::NotAcquired, false}, t);
        frame();
    }
};

}  // namespace

TEST_CASE("module: inspection upgrade removes old walkaround from every panel draft") {
    ModuleRig m;m.flight();m.panel("Hello",{{"surface","main"}});
    m.panel("CreateProfile",{{"name","Inspection test"},{"forAircraft",true}});m.drain();
    auto profile=m.app.workingProfile(),legacy=profile["cameras"][0];
    const auto oldId=fscs::profiles::newUuid(),oldGroup=fscs::profiles::newUuid();
    legacy["id"]=oldId;legacy["categoryId"]=oldGroup;legacy["mode"]="aircraftExterior";legacy["viewId"]=0;
    profile["categories"].push_back({{"id",oldGroup},{"name","Walkaround"},{"cameraIds",{oldId}}});
    m.panel("UpdateDraft",{{"ops",{{{"op","setCamera"},{"camera",legacy}},{{"op","setCategories"},{"categories",profile["categories"]}}}}},"main-1",m.app.draftRevision());m.drain();
    auto inspection=legacy;const auto newId=fscs::profiles::newUuid(),newGroup=fscs::profiles::newUuid();
    inspection["id"]=newId;inspection["categoryId"]=newGroup;
    inspection["walkaroundPerimeter"]={{10,-5,1},{10,5,1},{-10,5,1},{-10,-5,1}};
    inspection["walkaroundModelKey"]="asobo-c152";inspection["walkaroundVariantKey"]="";
    profile["categories"].push_back({{"id",newGroup},{"name","Walkaround inspection"},{"cameraIds",{newId}}});
    m.panel("UpdateDraft",{{"ops",{{{"op","setCamera"},{"camera",inspection}},{{"op","setCategories"},{"categories",profile["categories"]}}}}},"main-1",m.app.draftRevision());
    const auto event=m.lastEvent("DraftChanged");CHECK(event.is_object());
    bool removed=false,categories=false;
    for(const auto& op:event["payload"]["ops"]){
        if(js::str(op,"op")=="removeCamera"&&js::str(op,"cameraId")==oldId)removed=true;
        if(js::str(op,"op")=="setCategories"){categories=true;for(const auto& g:op["categories"])if(js::str(g,"id")==oldGroup)categories=false;}
    }
    CHECK(removed);CHECK(categories);
    for(const auto& c:m.app.workingProfile()["cameras"])CHECK(js::str(c,"id")!=oldId);
}

TEST_CASE("module: Hello returns an addressed snapshot; unknown boot ids are rejected") {
    ModuleRig m;
    m.drain();
    m.panel("Hello", {{"surface", "main"}});
    auto msgs = m.drain();
    bool snapshot = false;
    for (const auto& x : msgs)
        if (js::str(x, "name") == "Snapshot") {
            snapshot = true;
            CHECK_EQ(js::str(x, "to"), std::string("main-1"));
            CHECK_EQ(js::str(x["payload"], "moduleBootId"), std::string("boot-0123456789"));
            CHECK_EQ(js::str(x["payload"]["ownership"], "state"), std::string("Observing"));
        }
    CHECK(snapshot);
    json stale{{"protocolVersion", 2}, {"requestId", "main-9"}, {"uiInstanceId", "main-1"}, {"moduleBootId", "old-boot"},
               {"action", "SelectCamera"}, {"payload", json::object()}};
    m.app.onEvent(be::CommBusMessage{stale.dump()}, m.t);
    CHECK_EQ(js::str(m.ackFor("main-9"), "reason"), std::string("staleBoot"));
}

TEST_CASE("module: creating a profile for the loaded aircraft opens it and matches it") {
    ModuleRig m;
    m.flight();
    m.panel("Hello", {{"surface", "main"}});
    const auto id = m.panel("CreateProfile", {{"name", "My cameras"}, {"forAircraft", true}});
    CHECK_EQ(js::str(m.ackFor(id), "status"), std::string("Pending"));
    CHECK_EQ(m.app.repository().committed().profiles.size(), std::size_t{1});
    CHECK(m.app.workingProfile().is_object());
    CHECK(m.app.coordinator().canActivate());  // automatic mapping requires no wizard
    CHECK(m.app.coordinator().blockReason().empty());
}

TEST_CASE("module: installed airliner views stay editable and matched after restart") {
    ModuleRig seed;
    auto st = seed.app.repository().committed();
    st.txn = 1;
    auto& fleet = st.navigation["airlinerLibrary"];
    for (const std::string code : {"A320", "A350900", "A3501000"}) {
        auto doc = fscs::profiles::makeStarterProfile(code, "", code);
        const auto id = js::str(doc,"profileId");
        st.profiles[id].current = doc;
        fleet["types"][id] = code;
        fleet["aliases"][code] = {id,code.size()};
        if (code == "A350900") fleet["aliases"]["A350"] = {id,1};
    }
    const std::string path = "SimObjects/Airplanes/A350/presets/A350-1000/config/aircraft.cfg";
    ModuleRig m(std::map<std::string,std::string>{{"\\work\\fscs-store-a.json",fscs::profiles::Repository::serialize(st,{})}});
    m.flight(path);
    m.panel("Hello", {{"surface","main"}});
    CHECK_EQ(js::str(m.app.workingProfile(),"name"),std::string("A3501000"));
    CHECK(m.app.coordinator().canActivate());
    auto cam = m.app.workingProfile()["cameras"][0];
    cam["name"] = "My seat";
    cam["positionMetersFRD"] = {0.08,0.1,-0.04};
    m.panel("UpdateDraft", {{"ops", {{{"op","setCamera"},{"camera",cam}}}}}, "main-1", m.app.draftRevision());
    m.panel("CommitChanges", {{"backup",true}});
    m.frame(2);
    ModuleRig reload(m.storage.files);
    reload.flight("SimObjects/Airplanes/Fenix_A320/aircraft.cfg");
    CHECK_EQ(js::str(reload.app.workingProfile(),"name"),std::string("A320"));
    reload.flight("SimObjects/Airplanes/Asobo_C172SP/aircraft.cfg");
    CHECK_EQ(reload.app.repository().committed().profiles.size(),std::size_t{3});
    CHECK(!reload.app.coordinator().canActivate());
    reload.flight("SimObjects/Airplanes/A350/presets/A350-900/config/aircraft.cfg");
    CHECK_EQ(js::str(reload.app.workingProfile(),"name"),std::string("A350900"));
    reload.flight(path);
    CHECK(reload.app.coordinator().canActivate());
    CHECK(reload.app.workingProfile()["cameras"][0]["name"] == "My seat");
    CHECK(reload.app.workingProfile()["cameras"][0]["positionMetersFRD"] == cam["positionMetersFRD"]);
}

TEST_CASE("module: a streamed title learns a stable pilot origin once and restores it after switching and restarting") {
    ModuleRig seed;
    auto st = seed.app.repository().committed();
    st.txn = 1;
    auto generic = fscs::profiles::makeStarterProfile("Generic", "", "A320");
    auto streamed = fscs::profiles::makeStarterProfile("Streamed", "", "A320neo V2");
    auto exact = fscs::profiles::makeStarterProfile("Exact", "local", "Local");
    streamed["aircraftMatch"]["titles"] = {"A320neo V2"};
    streamed["calibration"]["nativePilotOrigin"] = true;
    streamed["cameras"][0]["positionMetersFRD"] = {.1,.2,-.3};
    for (const auto& doc : {generic,streamed,exact}) st.profiles[js::str(doc,"profileId")].current = doc;
    st.navigation["airlinerLibrary"]["aliases"]["A320"] = {generic["profileId"],4};
    ModuleRig m(std::map<std::string,std::string>{{"\\work\\fscs-store-a.json",fscs::profiles::Repository::serialize(st,{})}});
    m.flight("SimObjects/Airplanes/A320/aircraft.cfg","12.2.282174.999");
    CHECK(m.app.workingProfile()["name"]=="Generic");
    m.app.onEvent(be::AircraftTitle{"A320neo V2"},m.t);
    m.frame(40);
    CHECK(m.app.workingProfile()["name"]=="Streamed");
    CHECK(!m.app.coordinator().canActivate());
    m.camera.nativePilot = fscs::core::Vec3{0.,0.,0.};
    m.frame(10);
    m.camera.nativePilot = fscs::core::Vec3{.1,.5,-2.};
    m.frame(9);
    CHECK(!m.app.coordinator().canActivate());
    m.frame(23);
    CHECK(m.app.coordinator().canActivate());
    CHECK(m.camera.submitted.empty());
    m.camera.nativePilot = fscs::core::Vec3{1.,2.,3.};
    m.frame(20);
    m.panel("ActivateCamera",{{"cameraId",streamed["cameras"][0]["id"]}});
    m.app.onEvent(be::CameraStatus{SdkAvailability::Acquired,false},m.t);
    m.frame(65);
    CHECK(!m.camera.submitted.empty());
    CHECK_NEAR(m.camera.submitted.back().x,-.1,1e-5);
    CHECK_NEAR(m.camera.submitted.back().y,.8,1e-5);
    CHECK_NEAR(m.camera.submitted.back().z,-1.9,1e-5);
    m.camera.nativePilot.reset();
    m.flight("SimObjects/Airplanes/local/aircraft.cfg");
    m.app.onEvent(be::AircraftTitle{"A320neo V2"},m.t);
    m.frame(2);
    CHECK(m.app.workingProfile()["name"]=="Exact");
    m.flight("SimObjects/Airplanes/A320/aircraft.cfg");
    m.app.onEvent(be::AircraftTitle{"A320neo V2"},m.t);
    m.frame(40);
    CHECK(m.app.coordinator().canActivate());
    ModuleRig reload(m.storage.files);
    reload.flight("SimObjects/Airplanes/A320/aircraft.cfg","12.2.282174.999");
    reload.app.onEvent(be::AircraftTitle{"A320neo V2"},reload.t);
    reload.frame(60);
    CHECK(reload.app.coordinator().canActivate());
    CHECK_EQ(reload.camera.pilotReads,0);
    reload.panel("ActivateCamera",{{"cameraId",streamed["cameras"][0]["id"]}});
    reload.app.onEvent(be::CameraStatus{SdkAvailability::Acquired,false},reload.t);
    reload.frame(65);
    CHECK_NEAR(reload.camera.submitted.back().z,-1.9,1e-5);
    reload.flight("SimObjects/Airplanes/A320/presets/other/aircraft.cfg");
    reload.app.onEvent(be::AircraftTitle{"A320neo V2"},reload.t);
    reload.frame(60);
    CHECK(!reload.app.coordinator().canActivate());
    CHECK(reload.camera.pilotReads>0);
}

TEST_CASE("module: first-load alignment preserves draft and saved Fenix offsets, bindings and capture coordinates") {
    ModuleRig seed;
    auto st=seed.app.repository().committed();
    st.txn=1;
    auto doc=fscs::profiles::makeStarterProfile("My seat","fnx_32x","FenixA320 CFM SL");
    doc["aircraftMatch"]["variantKey"]="presets/fnx/fnx_320_cfm_sl/config";
    auto& seat=doc["cameras"][0];
    seat["name"]="Moved seat";
    seat["positionMetersFRD"]={-2.350041,.054709,-.775325};
    const auto id=js::str(doc,"profileId");
    st.profiles[id].current=doc;
    const std::string path="SimObjects/Airplanes/FNX_32X/presets/fnx/FNX_320_CFM_SL/config/aircraft.cfg";
    ModuleRig m(std::map<std::string,std::string>{{"\\work\\fscs-store-a.json",fscs::profiles::Repository::serialize(st,{})}});
    m.flight(path,"12.2.282174.999");
    m.panel("Hello",{{"surface","main"}});
    auto cam=m.app.workingProfile()["cameras"][0];
    cam["name"]="My preferred height";
    cam["positionMetersFRD"][2]=-.875325;
    m.panel("UpdateDraft",{{"ops",{{{"op","setCamera"},{"camera",cam}}}}},"main-1",m.app.draftRevision());
    const auto draft=m.app.workingProfile();
    const auto revision=m.app.draftRevision();
    const auto files=m.storage.files;
    m.camera.nativePilot=fscs::core::Vec3{.045291,.675325,-2.25};
    m.frame(75);
    CHECK(m.camera.submitted.empty());
    CHECK(m.app.workingProfile()==draft);
    CHECK_EQ(m.app.draftRevision(),revision);
    CHECK_EQ(m.app.repository().committed().txn,1);
    CHECK(m.app.repository().committed().bindings==st.bindings);
    CHECK(m.storage.files.at("\\work\\fscs-store-a.json")==files.at("\\work\\fscs-store-a.json"));
    m.drain();
    m.panel("CaptureView",{{"cameraId",cam["id"]}});
    SdkPose sample;
    sample.z=-2.15;
    m.app.onEvent(be::CameraData{sample},m.t);
    const auto captured=m.lastEvent("ViewCaptured");
    CHECK(captured.is_object());
    CHECK_NEAR(captured["payload"]["positionMetersFRD"][0].get<double>(),-2.350041,1e-6);
    const auto retry=m.panel("RecalibratePilot",{{"profileId",id}});
    CHECK_EQ(js::str(m.ackFor(retry),"status"),std::string("Completed"));
    m.camera.nativePilot.reset();
    m.frame(60);
    CHECK(m.app.workingProfile()==draft);
    m.camera.nativePilot=fscs::core::Vec3{.045291,.675325,-2.20};
    m.frame(60);
    CHECK(m.app.workingProfile()==draft);
    m.panel("CommitChanges",{{"backup",true}});
    m.frame(3);
    ModuleRig reload(m.storage.files);
    reload.flight(path,"12.2.282174.999");
    reload.frame(60);
    CHECK_EQ(reload.camera.pilotReads,0);
    CHECK(reload.app.workingProfile()["cameras"][0]["name"]==cam["name"]);
    reload.panel("ActivateCamera",{{"cameraId",cam["id"]}});
    reload.app.onEvent(be::CameraStatus{SdkAvailability::Acquired,false},reload.t);
    reload.frame(65);
    CHECK(!reload.camera.submitted.empty());
    const auto& pose=reload.camera.submitted.back();
    CHECK_NEAR(pose.x,-.054709,1e-5);
    CHECK_NEAR(pose.y,.875325,1e-5);
    CHECK_NEAR(pose.z,-2.1,1e-5);
}

TEST_CASE("module: XP aligns to the loaded ACF only and restores the body eyepoint before study finishes") {
    ModuleRig seed;
    auto st=seed.app.repository().committed();
    st.txn=1;
    auto doc=fscs::profiles::makeStarterProfile("Jet","jet","Jet");
    doc["aircraftMatch"]["variantKey"]="jet.acf";
    st.profiles[js::str(doc,"profileId")].current=doc;
    const std::string path="Aircraft/Jet/Jet.acf";
    const json geometry={{"acfProperties",{{"acf/_pe_xyz/0",-2.},{"acf/_pe_xyz/1",5.},{"acf/_pe_xyz/2",3.},
                                            {"acf/_cgY",1.},{"acf/_cgZ",33.}}}};
    ModuleRig m(std::map<std::string,std::string>{{"\\work\\fscs-store-a.json",fscs::profiles::Repository::serialize(st,{})}});
    m.flight(path,"X-Plane 12450");
    m.app.onEvent(be::AircraftGeometry{"Aircraft/Other/Jet.acf",geometry},m.t);
    m.frame(20);
    CHECK(!m.camera.xpEye);
    m.app.onEvent(be::AircraftGeometry{path,geometry},m.t);
    m.frame();
    CHECK(m.camera.xpEye.has_value());
    CHECK_NEAR(m.camera.xpEye->x,-.6096,1e-6);
    CHECK_NEAR(m.camera.xpEye->y,1.2192,1e-6);
    CHECK_NEAR(m.camera.xpEye->z,-9.144,1e-6);
    CHECK_EQ(m.camera.pilotReads,0);
    ModuleRig reload(m.storage.files);
    reload.flight(path,"X-Plane 12450");
    CHECK(reload.camera.xpEye.has_value());
    CHECK_NEAR(reload.camera.xpEye->z,-9.144,1e-6);
    CHECK(reload.camera.submitted.empty());
}

TEST_CASE("pilot calibration: stale callbacks, truncated files and failed storage never overwrite profiles") {
    PilotCalibration fit;
    FakeStorage storage;
    storage.deferred=true;
    fit.begin(storage,"first",0);
    fit.begin(storage,"second",0);
    storage.runDeferred();
    CHECK(fit.state==PilotCalibration::State::Waiting);
    storage.tearNextWrite=true;
    fit.save(storage,{1,2,3});
    storage.runDeferred();
    CHECK(fit.state==PilotCalibration::State::Temporary);
    fit.begin(storage,"second",0);
    storage.runDeferred();
    CHECK(!fit.origin);
    CHECK(fit.state==PilotCalibration::State::Waiting);
    fit.save(storage,{2,3,4});
    storage.runDeferred();
    CHECK(fit.state==PilotCalibration::State::Saved);
    fit.begin(storage,"second",0);
    fit.begin(storage,"first",0);
    storage.runDeferred();
    CHECK(!fit.origin);
    storage.failNextWrite=true;
    fit.save(storage,{3,4,5});
    storage.runDeferred();
    CHECK(fit.state==PilotCalibration::State::Temporary);
    CHECK(fit.origin.has_value());
    CHECK_EQ(storage.files.size(),std::size_t{1});
}

// Optionally validate the staged export through the production loader. All test
// writes stay in FakeStorage, even when the source is an installed store.
TEST_CASE("module: full staged airliner library loads and saves a camera edit") {
    const auto* root = std::getenv("FSCS_FLEET_TEST_STORE");
    if (!root || !*root) return;
    std::map<std::string,std::string> slots;
    std::ifstream bundle(std::string(root)+"/fscs-factory-v1.json",std::ios::binary);
    if (bundle.good()) {
        std::ostringstream contents;
        contents << bundle.rdbuf();
        slots["\\work\\fscs-factory-v1.json"]=contents.str();
    } else for (const std::string file : {"fscs-store-a.json","fscs-store-b.json"}) {
        std::ifstream input(std::string(root)+"/"+file,std::ios::binary);
        CHECK(input.good());
        std::ostringstream contents;
        contents << input.rdbuf();
        auto state = fscs::profiles::Repository::deserialize(contents.str(),nullptr,nullptr);
        CHECK(state.has_value());
        CHECK_EQ(state->navigation.at("airlinerLibrary").at("types").size(),std::size_t{188});
        for (const auto& [id,r] : state->profiles)
            CHECK(!fscs::profiles::toSnapshot(r.current).readOnly);
        slots["\\work\\"+file] = contents.str();
    }
    ModuleRig m(slots);
    const auto count = m.app.repository().committed().profiles.size();
    if (const auto* expected=std::getenv("FSCS_TEST_INSTALLED"))
        CHECK_EQ(count,std::size_t(188+std::atoi(expected)));
    const auto has = [&](const std::string& name) {
        for (const auto& [id,r] : m.app.repository().committed().profiles)
            if (js::str(r.current,"name")==name) return true;
        return false;
    };
    if (const auto* expected = std::getenv("FSCS_TEST_INSTALLED")) {
        int checked = 0;
        for (const auto& [id,r] : m.app.repository().committed().profiles) {
            const auto& match = js::object(r.current,"aircraftMatch");
            const auto model=js::str(match,"modelKey"), variant=js::str(match,"variantKey");
            const auto& titles = js::array(match,"titles");
            if (model.empty() && titles.empty()) continue;
            const bool xp = variant.ends_with(".acf");
            json targetDoc,referencePlan;
            if (const auto* folder=std::getenv("FSCS_TEST_TARGETS")) {
                const auto filename="fscs-targets-v1-"+id+".json";
                std::ifstream input(std::string(folder)+"/"+filename,std::ios::binary);
                CHECK(input.good());
                std::ostringstream contents;
                contents << input.rdbuf();
                m.storage.files["\\work\\"+filename]=contents.str();
                const auto envelope=js::parse(contents.str());
                targetDoc=js::parse(js::str(envelope,"body"));
                referencePlan=js::parse(js::str(envelope,"airframe"));
                CHECK_EQ(js::str(targetDoc,"profile"),id);
                CHECK(!js::array(targetDoc,"targets").empty());
            }
            const auto path = xp ? "Aircraft/"+model+"/"+variant :
                "SimObjects/Airplanes/"+(model.empty() ? "streamed-"+id : model)+(variant.empty() ? "" : "/"+variant)+"/aircraft.cfg";
            m.camera.submitted.clear();
            m.camera.nativePilot.reset();
            m.camera.xpEye.reset();
            m.flight(path,xp ? "X-Plane 12450" : "12.2.282174.999");
            for (const auto& title:titles) {
                m.app.onEvent(be::AircraftTitle{title.get<std::string>()},m.t);
                m.frame(2);
                CHECK_EQ(js::str(m.app.workingProfile(),"profileId"),id);
            }
            CHECK_EQ(js::str(m.app.workingProfile(),"profileId"),id);
            fscs::core::Vec3 expectedOffset{};
            if (xp) {
                auto eye=PilotCalibration::vector(js::get(targetDoc,"eye")).value_or(fscs::core::Vec3{-.9144,-.4572,-1.8288});
                m.app.onEvent(be::AircraftGeometry{path,{{"acfProperties",{{"acf/_pe_xyz/0",eye.y/.3048},{"acf/_pe_xyz/1",-eye.z/.3048},
                    {"acf/_pe_xyz/2",-eye.x/.3048},{"acf/_cgY",1.},{"acf/_cgZ",50.}}}}},m.t);
                m.frame(2);
                CHECK(m.camera.xpEye.has_value());
            } else if (!titles.empty()) {
                m.frame(40);
                m.panel("ActivateCamera",{{"cameraId",r.current["defaultCameraId"]}});
                CHECK(m.camera.submitted.empty());
                m.camera.nativePilot = fscs::core::Vec3{.07,.39,-1.2};
                expectedOffset=*m.camera.nativePilot;
                m.frame(36);
            } else {
                const auto reference=PilotCalibration::legacyPilot(match);
                CHECK(reference.has_value());
                expectedOffset={.03,.05,.07};
                m.camera.nativePilot = fscs::core::Vec3{-reference->y, -reference->z,reference->x}+expectedOffset;
                m.frame(65);
            }
            if (!targetDoc.is_null()) {
                if (!xp) {
                    SdkPose seat;
                    seat.referential=Referential::SimObject;
                    seat.x=js::num(targetDoc,"left",0);
                    if (titles.empty()) {
                        auto body=*PilotCalibration::vector(js::get(targetDoc,"eye"))+*PilotCalibration::legacyPilot(match);
                        seat.x=-body.y;seat.y=-body.z;seat.z=body.x;
                    }
                    m.camera.presetBody=seat;
                    be::MotionTelemetry motion;
                    motion.motion.parkingBrake=1;
                    for (int i=0;i<16;++i) {
                        m.app.onEvent(motion,m.t);
                        m.frame(18);
                    }
                }
                bool saved=false;
                for (const auto& [key,bytes]:m.storage.files) {
                    if (key.find("fscs-fits-v1-")==std::string::npos) continue;
                    const auto fit=js::parse(js::str(js::parse(bytes),"body"));
                    if (js::str(fit,"key").find(id)==std::string::npos) continue;
                    CHECK(js::array(fit,"protected").empty());
                    CHECK_EQ(js::object(fit,"planned").size(),js::object(referencePlan,"views").size());
                    CHECK(PilotCalibration::vector(js::get(fit,"shift"))->length()<.0001);
                    saved=true;
                }
                CHECK(saved);
            }
            CHECK(m.camera.submitted.empty());
            for (const auto& c:r.current["cameras"]) {
                m.panel("ActivateCamera",{{"cameraId",c["id"]}});
                if (m.camera.submitted.empty()) m.app.onEvent(be::CameraStatus{SdkAvailability::Acquired,false},m.t);
                m.frame(65);
                CHECK_EQ(m.app.coordinator().activeCameraId(),js::str(c,"id"));
                CHECK(!m.camera.submitted.empty());
                const auto& pose=m.camera.submitted.back();
                const bool inside=c["mode"]=="aircraftCockpit";
                CHECK(pose.referential==(inside ? Referential::Eyepoint : Referential::SimObject));
                const auto offset=inside ? expectedOffset : fscs::core::Vec3{};
                const auto& frd=c["positionMetersFRD"];
                // XP uses the default SDK adapter and converts back to body
                // axes in writeHead. The verified MSFS build has X positive left.
                const auto& plan=js::object(js::object(referencePlan,"views"),js::str(c,"id").c_str());
                const auto delta=PilotCalibration::vector(js::get(plan,"d")).value_or(fscs::core::Vec3{});
                CHECK_NEAR(pose.x,offset.x+(xp ? 1. : -1.)*(frd[1].get<double>()+delta.y),1e-5);
                CHECK_NEAR(pose.y,offset.y-frd[2].get<double>()-delta.z,1e-5);
                CHECK_NEAR(pose.z,offset.z+frd[0].get<double>()+delta.x,1e-5);
                CHECK_NEAR(pose.fovRad,c["projection"]["value"].get<double>(),1e-5);
            }
            m.services.sent.clear();
            m.seen=0;
            ++checked;
        }
        CHECK_EQ(checked,std::atoi(expected));
    }
    if (std::getenv("FSCS_TEST_INI_A380")) {
        m.camera.submitted.clear();
        m.camera.nativePilot.reset();
        const std::string rr="SimObjects/Airplanes/inibuilds-a380/presets/inibuilds/a380-800_rr_basic/config/aircraft.cfg";
        m.flight(rr,"12.2.282174.999");
        const auto p=m.app.workingProfile();
        CHECK_EQ(js::str(p,"name"),std::string("iniBuilds A380-800 RR Basic"));
        CHECK_EQ(p["cameras"].size(),std::size_t{57});
        CHECK(p["cameras"][0]["positionMetersFRD"]==json::array({8.470916,.021189,-5.840405}));
        for (const auto& c:p["cameras"]) {
            CHECK(js::boolean(c,"favorite",false));
            m.panel("ActivateCamera",{{"cameraId",c["id"]}});
            if (m.camera.submitted.empty()) m.app.onEvent(be::CameraStatus{SdkAvailability::Acquired,false},m.t);
            m.frame(65);
            CHECK_EQ(m.app.coordinator().activeCameraId(),js::str(c,"id"));
            CHECK(!m.camera.submitted.empty());
            const auto& pose=m.camera.submitted.back();
            CHECK(pose.referential==(c["mode"]=="aircraftCockpit"?Referential::Eyepoint:Referential::SimObject));
            const auto& frd=c["positionMetersFRD"];
            // The full fleet test above learned a nonzero offset. It must be
            // restored on the return flight, with no new sample available.
            const bool aligned=std::getenv("FSCS_TEST_INSTALLED") && c["mode"]=="aircraftCockpit";
            CHECK_NEAR(pose.x,(aligned?.03:0.)-frd[1].get<double>(),1e-5);
            CHECK_NEAR(pose.y,(aligned?.05:0.)-frd[2].get<double>(),1e-5);
            CHECK_NEAR(pose.z,(aligned?.07:0.)+frd[0].get<double>(),1e-5);
            CHECK_NEAR(pose.fovRad,c["projection"]["value"].get<double>(),1e-5);
        }
        m.flight("SimObjects/Airplanes/inibuilds-a380/presets/inibuilds/a380-800_ea_basic/config/aircraft.cfg");
        CHECK_EQ(js::str(m.app.workingProfile(),"name"),std::string(has("iniBuilds A380-800 EA Basic")?"iniBuilds A380-800 EA Basic":"Airbus A380-800"));
        m.flight(rr);
        CHECK_EQ(js::str(m.app.workingProfile(),"profileId"),js::str(p,"profileId"));
    }
    m.flight("SimObjects/Airplanes/fnx_32x/aircraft.cfg");
    m.app.onEvent(be::AircraftTitle{"FenixA320 CFM SL"},m.t);
    m.frame(2);
    CHECK_EQ(js::str(m.app.workingProfile(),"name"),std::string("Airbus A320"));
    m.flight("SimObjects/Airplanes/A350/presets/inibuilds/a350-1000_default_cabin/config/aircraft.cfg");
    CHECK_EQ(js::str(m.app.workingProfile(),"name"),std::string(has("iniBuilds A350-1000")?"iniBuilds A350-1000":"Airbus A350-1000"));
    const bool fenix = has("Fenix A320 CFM SL");
    const std::string path = fenix ? "SimObjects/Airplanes/FNX_32X/presets/fnx/FNX_320_CFM_SL/config/aircraft.cfg"
                                   : "Aircraft/Zibo B737-800X 4.05.33/b738.acf";
    m.flight(path);
    m.panel("Hello", {{"surface","main"}});
    CHECK_EQ(js::str(m.app.workingProfile(),"name"),std::string(fenix?"Fenix A320 CFM SL":has("Zibo 737-800")?"Zibo 737-800":"Boeing 737-800"));
    auto cam=m.app.workingProfile()["cameras"][0];
    cam["name"]="My pilot";
    cam["positionMetersFRD"]={.05,.03,-.02};
    m.panel("UpdateDraft", {{"ops", {{{"op","setCamera"},{"camera",cam}}}}}, "main-1", m.app.draftRevision());
    m.panel("CommitChanges", {{"backup",true}});
    m.frame(3);
    ModuleRig restored(m.storage.files);
    restored.flight(path);
    CHECK_EQ(restored.app.repository().committed().profiles.size(),count);
    CHECK(restored.app.workingProfile()["cameras"][0]["name"] == "My pilot");
    CHECK(restored.app.workingProfile()["cameras"][0]["positionMetersFRD"] == cam["positionMetersFRD"]);
}

TEST_CASE("module: generated aircraft profiles validate, rekey and preserve the previous set") {
    ModuleRig m;
    m.flight("SimObjects/Airplanes/Custom/variants/test/aircraft.cfg");
    m.panel("Hello", {{"surface", "main"}});
    m.panel("CreateProfile", {{"name", "Manual"}, {"forAircraft", true}});
    m.drain();
    const auto original = m.app.workingProfile();
    auto source = fscs::profiles::makeStarterProfile("Generated", "custom", "Custom");
    auto outside = source["cameras"][0];
    outside["id"] = fscs::profiles::newUuid();
    outside["name"] = "Chase";
    outside["viewId"] = 2;
    outside["mode"] = "aircraftExterior";
    outside["positionMetersFRD"] = {-41.0, 0, -6.5};
    outside["interaction"] = false;
    outside["requiredCapabilities"] = json::array();
    outside["trackingPolicy"] = "off";
    source["categories"][0]["cameraIds"].push_back(outside["id"]);
    source["categories"][0]["defaultCameraId"] = outside["id"];
    source["cameras"].push_back(outside);
    json request{{"name","Generated"},{"from","generated"},{"expectedAircraftModelKey","custom"},
                 {"forAircraft",true},{"expectedVariantKey","variants/wrong"},{"categories",source["categories"]},
                 {"cameras",source["cameras"]},{"defaultCameraId",source["defaultCameraId"]}};
    auto submit = [&]() { return js::str(m.ackFor(m.panel("CreateProfile",request)), "status"); };
    CHECK_EQ(submit(), std::string("Rejected"));
    request["expectedVariantKey"] = "variants/test";
    request["cameras"][0]["mode"] = "airport";
    CHECK_EQ(submit(), std::string("Rejected"));
    request["cameras"][0]["mode"] = "aircraftCockpit";
    request["cameras"][1]["positionMetersFRD"] = {90000,0,0};
    CHECK_EQ(submit(), std::string("Rejected"));
    CHECK(m.app.workingProfile() == original);
    request["cameras"] = source["cameras"];
    CHECK_EQ(submit(), std::string("Pending"));
    m.frame(2);
    const auto saved = m.app.workingProfile();
    CHECK_EQ(m.app.repository().committed().profiles.size(), std::size_t{2});
    CHECK(saved["profileId"] != original["profileId"]);
    CHECK(saved["cameras"][1]["id"] != outside["id"]);
    CHECK(saved["categories"][0]["defaultCameraId"] == saved["cameras"][1]["id"]);
    CHECK(saved["cameras"][1]["positionMetersFRD"] == outside["positionMetersFRD"]);
    CHECK(saved["aircraftMatch"]["modelKey"] == "custom");
    CHECK(saved["aircraftMatch"]["variantKey"] == "variants/test");
    CHECK(m.app.coordinator().canActivate());
    m.flight("SimObjects/Airplanes/Custom/variants/long/aircraft.cfg");
    CHECK(m.app.workingProfile()["profileId"] == original["profileId"]);
    m.flight("SimObjects/Airplanes/Custom/variants/test/aircraft.cfg");
    CHECK(m.app.workingProfile()["profileId"] == saved["profileId"]);
}

TEST_CASE("module: imported views can be copied to any loaded aircraft without replacing either profile") {
    for (const auto* aircraft : {"SimObjects\\Airplanes\\Custom-Turboprop\\aircraft.cfg", "SimObjects\\Airplanes\\Custom-Helicopter\\aircraft.cfg"}) {
        ModuleRig m; m.flight(aircraft);
        m.panel("CreateProfile", {{"name", "Existing target views"}, {"forAircraft", true}});
        const json existing = m.app.workingProfile();
        const auto targetKey = js::str(existing["aircraftMatch"], "modelKey");
        auto source = fscs::profiles::makeA320Profile("other-aircraft", "Source airliner");
        source["cameras"][0]["positionMetersFRD"] = {1.25, -0.75, 0.2};
        source["cameras"][0]["projection"]["value"] = 45.0 * fscs::core::kDegToRad;
        const auto importedRequest = m.panel("ImportProfile", {{"code", source.dump()}});
        const auto importAck = m.ackFor(importedRequest);
        CHECK_EQ(js::str(importAck,"status"), std::string("Pending"));
        const auto importedId = js::str(importAck["result"], "profileId");
        CHECK(!importedId.empty());
        const json imported = m.app.repository().committed().profiles.at(importedId).current;
        const auto request = m.panel("CreateProfile", {{"name", "Adapted views"}, {"from", "profile"}, {"profileId", importedId},
            {"forAircraft", true}, {"expectedAircraftModelKey", targetKey}});
        CHECK_EQ(js::str(m.ackFor(request), "status"), std::string("Pending"));
        const json copied = m.app.workingProfile();
        const auto copiedId = js::str(copied, "profileId");
        CHECK(copiedId != importedId);
        CHECK_EQ(m.app.repository().committed().profiles.size(), std::size_t{3});
        CHECK(m.app.repository().committed().profiles.at(importedId).current == imported);
        CHECK(m.app.repository().committed().profiles.at(js::str(existing,"profileId")).current == existing);
        CHECK_EQ(js::str(copied["aircraftMatch"], "modelKey"), targetKey);
        CHECK(copied["calibration"] == imported["calibration"]);
        CHECK_EQ(copied["cameras"].size(), imported["cameras"].size());
        for (std::size_t i=0; i<copied["cameras"].size(); ++i) {
            auto before = imported["cameras"][i], after = copied["cameras"][i];
            CHECK(before["id"] != after["id"]);
            CHECK(before["categoryId"] != after["categoryId"]);
            before.erase("id"); before.erase("categoryId"); after.erase("id"); after.erase("categoryId");
            CHECK(before == after); // poses, lens, motion, behaviour and future optional settings survive
        }
        auto validCopy = copied;
        CHECK(fscs::profiles::validateProfile(validCopy).ok());
        CHECK(m.app.coordinator().canActivate());
        CHECK(m.app.coordinator().blockReason().empty());
        m.panel("ActivateCamera", {{"cameraId", js::str(copied,"defaultCameraId")}});
        m.app.onEvent(be::CameraStatus{SdkAvailability::Acquired, false}, m.t); m.frame();
        CHECK(m.app.coordinator().ownership() == Ownership::Active);
        CHECK(!m.camera.submitted.empty());
        // The copied profile is preferred even when the target already had views.
        m.flight("SimObjects\\Airplanes\\Unrelated\\aircraft.cfg");
        m.flight(aircraft); m.frame(2);
        CHECK_EQ(js::str(m.app.workingProfile(), "profileId"), copiedId);
    }
}

TEST_CASE("module: cross-aircraft copy checks the current aircraft and preserves unsaved drafts") {
    ModuleRig m;
    auto request = m.panel("CreateProfile", {{"name", "No aircraft"}, {"forAircraft", true}});
    CHECK_EQ(js::str(m.ackFor(request), "status"), std::string("Rejected"));
    CHECK(m.app.repository().committed().profiles.empty());
    m.flight(); m.panel("CreateProfile", {{"name", "Original"}, {"forAircraft", true}});
    const json original = m.app.workingProfile();
    const auto originalId = js::str(original,"profileId");
    json cam = original["cameras"][0]; cam["name"] = "Unsaved view";
    m.panel("UpdateDraft", {{"ops", {{{"op", "setCamera"}, {"camera", cam}}}}}, "main-1", m.app.draftRevision());
    auto payload = json{{"name", "Copied"}, {"from", "profile"}, {"profileId", originalId}, {"forAircraft", true}};
    request = m.panel("CreateProfile", payload);
    CHECK_EQ(js::str(m.ackFor(request), "reason"), std::string("unsavedChanges"));
    payload["discard"] = true; payload["expectedAircraftModelKey"] = "previous-aircraft";
    request = m.panel("CreateProfile", payload);
    CHECK_EQ(js::str(m.ackFor(request), "status"), std::string("Rejected"));
    CHECK_EQ(m.app.repository().committed().profiles.size(), std::size_t{1});
    CHECK_EQ(js::str(m.app.workingProfile()["cameras"][0],"name"), std::string("Unsaved view"));
    // Legacy Save as New must include the draft, without modifying its source.
    request = m.panel("CreateProfile", {{"name", "Saved draft copy"}, {"copyOf", originalId}, {"forAircraft", false}});
    CHECK_EQ(js::str(m.ackFor(request), "status"), std::string("Pending"));
    CHECK_EQ(js::str(m.app.workingProfile()["cameras"][0],"name"), std::string("Unsaved view"));
    CHECK(m.app.repository().committed().profiles.at(originalId).current == original);
    CHECK(!m.app.dirty());
}

TEST_CASE("module: copying read-only imported profiles cannot bypass feature requirements") {
    ModuleRig m; m.flight();
    auto source = fscs::profiles::makeStarterProfile("Future profile", "other-aircraft", "Other aircraft");
    source["requiredSchemaFeatures"] = {"future-camera-feature"};
    const auto importedRequest = m.panel("ImportProfile", {{"code", source.dump()}});
    const auto importedId = js::str(m.ackFor(importedRequest)["result"], "profileId");
    CHECK(!importedId.empty());
    const auto request = m.panel("CreateProfile", {{"name", "Unsafe copy"}, {"from", "profile"}, {"profileId", importedId}, {"forAircraft", true}});
    CHECK_EQ(js::str(m.ackFor(request), "status"), std::string("Rejected"));
    CHECK_EQ(m.app.repository().committed().profiles.size(), std::size_t{1});
}

TEST_CASE("module: drafts are module-owned, mirrored to every surface, and saved as one transaction") {
    ModuleRig m;
    m.flight();
    m.panel("Hello", {{"surface", "main"}});
    m.panel("Hello", {{"surface", "mini"}}, "mini-1");
    m.panel("CreateProfile", {{"name", "Cams"}, {"forAircraft", true}});
    m.drain();
    json cam = m.app.workingProfile()["cameras"][0];
    cam["name"] = "Captain";
    const auto rev = m.app.draftRevision();
    const auto upd = m.panel("UpdateDraft", {{"ops", {{{"op", "setCamera"}, {"camera", cam}}}}}, "main-1", rev);
    auto msgs = m.drain();
    bool ack = false, mirrored = false;
    for (const auto& x : msgs) {
        if (js::str(x, "requestId") == upd) ack = js::str(x, "status") == "Completed";
        if (js::str(x, "name") == "DraftChanged") mirrored = js::boolean(x["payload"]["dirty"], "profile", false);
    }
    CHECK(ack);
    CHECK(mirrored);  // broadcast: the mini surface receives the same message
    CHECK(m.app.dirty());

    // A stale draft revision is refused.
    CHECK_EQ(js::str(m.ackFor(m.panel("UpdateDraft", {{"ops", {{{"op", "setCamera"}, {"camera", cam}}}}}, "mini-1", rev)), "reason"),
             std::string("staleDraft"));

    const auto save = m.panel("CommitChanges", {{"backup", true}});
    (void)save;
    const json done = m.lastEvent("CommitCompleted");
    CHECK_EQ(js::str(done["payload"], "status"), std::string("Committed"));
    CHECK(!m.app.dirty());
    CHECK_EQ(js::str(m.app.repository().committed().profiles.begin()->second.current["cameras"][0], "name"), std::string("Captain"));
}

TEST_CASE("module: a failed save keeps the draft and reports why") {
    ModuleRig m;
    m.flight();
    m.panel("CreateProfile", {{"name", "Cams"}, {"forAircraft", true}});
    json cam = m.app.workingProfile()["cameras"][0];
    cam["name"] = "Changed";
    m.panel("UpdateDraft", {{"ops", {{{"op", "setCamera"}, {"camera", cam}}}}}, "main-1", m.app.draftRevision());
    m.drain();
    m.storage.failNextWrite = true;
    m.panel("CommitChanges");
    const json done = m.lastEvent("CommitCompleted");
    CHECK_EQ(js::str(done["payload"], "status"), std::string("Failed"));
    CHECK(m.app.dirty());
    CHECK_EQ(js::str(m.app.workingProfile()["cameras"][0], "name"), std::string("Changed"));
}

TEST_CASE("module: invalid draft operations are rejected before they reach the camera") {
    ModuleRig m;
    m.flight();
    m.panel("CreateProfile", {{"name", "Cams"}, {"forAircraft", true}});
    json cam = m.app.workingProfile()["cameras"][0];
    cam["projection"]["value"] = 9.0;
    const auto id = m.panel("UpdateDraft", {{"ops", {{{"op", "setCamera"}, {"camera", cam}}}}}, "main-1", m.app.draftRevision());
    const json ack = m.ackFor(id);
    CHECK_EQ(js::str(ack, "status"), std::string("Rejected"));
    CHECK(!m.app.dirty());
}

TEST_CASE("module: switching aircraft opens the matching profile when the draft is clean") {
    ModuleRig m;
    m.flight();
    m.panel("CreateProfile", {{"name", "C172"}, {"forAircraft", true}});
    const std::string c172 = js::str(m.app.workingProfile(), "profileId");
    m.flight("SimObjects\\Airplanes\\Other-Jet\\aircraft.cfg");
    m.panel("CreateProfile", {{"name", "Jet"}, {"forAircraft", true}});
    CHECK(js::str(m.app.workingProfile(), "profileId") != c172);
    m.flight("SimObjects\\Airplanes\\Asobo-C152\\aircraft.cfg");
    m.frame(2);
    CHECK_EQ(js::str(m.app.workingProfile(), "profileId"), c172);
}

TEST_CASE("module: OpenProfile refuses to drop unsaved changes unless asked") {
    ModuleRig m;
    m.flight();
    m.panel("CreateProfile", {{"name", "A"}, {"forAircraft", true}});
    const std::string a = js::str(m.app.workingProfile(), "profileId");
    m.panel("CreateProfile", {{"name", "B"}, {"forAircraft", true}});
    json cam = m.app.workingProfile()["cameras"][0];
    cam["name"] = "Edited";
    m.panel("UpdateDraft", {{"ops", {{{"op", "setCamera"}, {"camera", cam}}}}}, "main-1", m.app.draftRevision());
    m.drain();
    CHECK_EQ(js::str(m.ackFor(m.panel("OpenProfile", {{"profileId", a}})), "reason"), std::string("unsavedChanges"));
    CHECK_EQ(js::str(m.ackFor(m.panel("OpenProfile", {{"profileId", a}, {"discard", true}})), "status"), std::string("Completed"));
    CHECK_EQ(js::str(m.app.workingProfile(), "profileId"), a);
}

TEST_CASE("module: export and import round-trip inside the module") {
    ModuleRig m;
    m.flight();
    m.panel("CreateProfile", {{"name", "Source"}, {"forAircraft", true}});
    m.drain();
    const std::string src = js::str(m.app.workingProfile(), "profileId");
    const json exp = m.ackFor(m.panel("ExportProfile", {{"profileId", src}}));
    const std::string code = js::str(exp["result"], "code");
    CHECK(!code.empty());
    m.panel("ImportProfile", {{"code", code}});
    const json done = m.lastEvent("CommitCompleted");
    CHECK_EQ(js::str(done["payload"], "status"), std::string("Committed"));
    CHECK_EQ(m.app.repository().committed().profiles.size(), std::size_t{2});
}

TEST_CASE("module: chunked panel messages are reassembled; release works even before a snapshot") {
    ModuleRig m;
    m.flight();
    json big{{"protocolVersion", 2}, {"requestId", "main-77"}, {"uiInstanceId", "main-1"}, {"action", "ImportProfile"},
             {"payload", {{"code", std::string(9000, ' ') + "{}"}}}};
    for (const auto& piece : fscs::protocol::chunk(big.dump(), "ui-1")) m.app.onEvent(be::CommBusMessage{piece}, m.t);
    const json ack = m.ackFor("main-77");
    CHECK_EQ(js::str(ack, "status"), std::string("Rejected"));  // reached the handler intact
    json rel{{"protocolVersion", 2}, {"requestId", "mini-5"}, {"uiInstanceId", "mini-x"}, {"moduleBootId", "anything"}, {"action", "ReleaseCamera"}};
    m.app.onEvent(be::CommBusMessage{rel.dump()}, m.t);
    CHECK_EQ(js::str(m.ackFor("mini-5"), "status"), std::string("Completed"));
}

TEST_CASE("module: bindings map through the simulator and drive actions with the editor closed") {
    ModuleRig m;
    m.flight();
    m.panel("CreateProfile", {{"name", "Cams"}, {"forAircraft", true}});
    CHECK(!m.services.mapped.empty());
    const auto& defs = m.services.mapped;
    const auto i = static_cast<std::size_t>(std::find(defs.begin(), defs.end(), "VK_LCONTROL+VK_LMENU+R") - defs.begin());
    CHECK(i < defs.size());
    m.app.onEvent(be::InputEvent{i, true, 0, false}, m.t);  // no panel needed
    CHECK(m.app.coordinator().ownership() == Ownership::Observing);
}

TEST_CASE("module: saved-profile startup registers bindings without opening a panel") {
    ModuleRig first;
    first.flight();
    first.panel("CreateProfile", {{"name", "Saved cameras"}, {"forAircraft", true}});
    FakeBackend camera;
    FakeServices services;
    ModuleApp restarted(camera, services, first.storage, "restart-boot", "test");
    restarted.start(0);
    CHECK(restarted.workingProfile().is_object());
    CHECK(!services.mapped.empty());
    CHECK(std::find(services.mapped.begin(), services.mapped.end(), "VK_LCONTROL+VK_LMENU+1") != services.mapped.end());
    const auto savedId = js::str(restarted.workingProfile(), "profileId");
    restarted.onEvent(be::Connected{"1.8.16.0"}, 1);
    restarted.onEvent(be::AircraftLoaded{"SimObjects\\Airplanes\\Asobo-C152\\aircraft.cfg"}, 1);
    CHECK(restarted.coordinator().profile() == nullptr);
    restarted.update(2);
    CHECK(restarted.coordinator().profile() != nullptr);
    CHECK_EQ(js::str(restarted.workingProfile(), "profileId"), savedId);
    CHECK(restarted.coordinator().ownership() == Ownership::Observing);
}

TEST_CASE("module: state events are coalesced and paused simulators get one fresh snapshot on resume") {
    ModuleRig m;
    m.flight();
    m.panel("Hello", {{"surface", "main"}});
    m.drain();
    m.app.onEvent(be::Paused{true}, m.t);
    for (int i = 0; i < 20; ++i) m.app.onEvent(be::AircraftTitle{"Livery " + std::to_string(i)}, m.t);
    m.frame(10);
    auto during = m.drain();
    CHECK(during.empty());  // nothing streamed while JS is paused
    m.app.onEvent(be::Paused{false}, m.t);
    auto after = m.drain();
    int snapshots = 0;
    for (const auto& x : after) snapshots += js::str(x, "name") == "Snapshot";
    CHECK_EQ(snapshots, 1);
}

TEST_CASE("module: pinning the mini panel is saved as a preference and never marks edits unsaved") {
    ModuleRig m;
    m.flight();
    m.panel("CreateProfile", {{"name", "Cams"}, {"forAircraft", true}});
    json settings = m.app.repository().committed().settings;
    settings["ui"]["miniPinned"] = true;
    m.panel("UpdateDraft", {{"ops", {{{"op", "setSettings"}, {"settings", settings}}}}}, "mini-1", m.app.draftRevision());
    CHECK(!m.app.dirty());
    CHECK(m.app.repository().committed().settings["ui"]["miniPinned"].get<bool>());
}

TEST_CASE("module: text focus in a panel suppresses bindings except Release Camera") {
    ModuleRig m;
    m.flight();
    m.panel("CreateProfile", {{"name", "Cams"}, {"forAircraft", true}});
    m.panel("TextFocus", {{"focused", true}});
    const auto& defs = m.services.mapped;
    const auto i = static_cast<std::size_t>(std::find(defs.begin(), defs.end(), "VK_LCONTROL+VK_LMENU+1") - defs.begin());
    m.app.onEvent(be::InputEvent{i, true, 0, false}, m.t);
    CHECK(m.app.coordinator().ownership() == Ownership::Observing);  // the view-1 key was ignored
}

TEST_CASE("module: camera directions are automatic and stale panels cannot flip them") {
    ModuleRig m;m.flight();m.panel("CreateProfile", {{"name", "Cams"}, {"forAircraft", true}});
    CHECK(m.app.coordinator().canActivate());
    const auto before=m.app.coordinator().qualificationState().contract.toJson();
    for(const char* action:{"QualificationStart","QualificationProbe","QualificationRestore","QualificationRecord"}) {
        const auto id=m.panel(action,{{"axis","forward"},{"answers",{{"pitch","reversed"}}}});
        CHECK_EQ(js::str(m.ackFor(id),"status"),std::string("Rejected"));
        CHECK(m.app.coordinator().qualificationState().contract.toJson()==before);
    }
}

TEST_CASE("module: C172 complete profile installs once, opens by default and never acquires the camera") {
    ModuleRig m;
    m.flight("SimObjects\\Airplanes\\asobo_c172sp_g1000\\aircraft.cfg");
    m.frame(2);
    CHECK_EQ(js::str(m.app.workingProfile(), "builtinTemplate"), std::string("c172-complete-v1"));
    CHECK_EQ(m.app.workingProfile()["cameras"].size(), std::size_t{20});
    CHECK(m.app.coordinator().ownership() == Ownership::Observing);
    const auto id = js::str(m.app.workingProfile(), "profileId");
    const auto txn = m.app.repository().committed().txn;
    m.flight("SimObjects\\Airplanes\\Other-Jet\\aircraft.cfg");
    m.flight("SimObjects\\Airplanes\\asobo_c172sp_g1000\\aircraft.cfg");
    m.frame(2);
    CHECK_EQ(js::str(m.app.workingProfile(), "profileId"), id);
    CHECK_EQ(m.app.repository().committed().txn, txn);
    CHECK_EQ(m.app.repository().committed().profiles.size(), std::size_t{1});
}

TEST_CASE("module: A320 variants get independent starters without camera acquisition or repeat installation") {
    ModuleRig m;
    std::set<std::string> ids;
    for (const auto* model : {"inibuilds-aircraft-a320neo", "FlyByWire_A32NX", "FNX_320_CFM"}) {
        const std::string path = std::string("SimObjects\\Airplanes\\") + model + "\\aircraft.cfg";
        m.flight(path);
        m.frame(2);
        CHECK_EQ(js::str(m.app.workingProfile(), "builtinTemplate"), std::string("a320-eyepoint-v1"));
        CHECK_EQ(m.app.workingProfile()["cameras"].size(), std::size_t{12});
        CHECK(m.app.coordinator().ownership() == Ownership::Observing);
        const auto id = js::str(m.app.workingProfile(), "profileId");
        CHECK(ids.insert(id).second);
        const auto txn = m.app.repository().committed().txn;
        m.flight(path); m.frame(2);
        CHECK_EQ(js::str(m.app.workingProfile(), "profileId"), id);
        CHECK_EQ(m.app.repository().committed().txn, txn);
    }
    CHECK_EQ(m.app.repository().committed().profiles.size(), std::size_t{3});
}

TEST_CASE("module: existing A320 custom profiles survive startup and explicit new profiles get starter views") {
    ModuleRig seed;
    const std::string path = "SimObjects\\Airplanes\\FlyByWire_A32NX\\aircraft.cfg";
    seed.flight(path); seed.frame(2);
    auto state = seed.app.repository().committed();
    const auto modelKey = js::str(seed.app.workingProfile()["aircraftMatch"], "modelKey");
    auto custom = fscs::profiles::makeStarterProfile("My calibrated A32NX", modelKey, "A32NX");
    custom["cameras"][0]["positionMetersFRD"] = {.2, -.1, .15};
    const auto id = js::str(custom, "profileId");
    state.profiles.clear(); state.profiles[id].current = custom;
    state.navigation["lastProfileId"] = id;
    state.navigation["lastByModel"][modelKey] = id;
    FakeStorage storage;
    storage.files["\\work\\fscs-store-a.json"] = fscs::profiles::Repository::serialize(state, {});
    FakeBackend camera; FakeServices services;
    ModuleApp restored(camera, services, storage, "a320-restart", "test");
    restored.start(0);
    restored.onEvent(be::Connected{"1.8.16.0"}, 1);
    restored.onEvent(be::AircraftLoaded{path}, 1);
    restored.update(2);
    CHECK_EQ(restored.repository().committed().profiles.size(), std::size_t{1});
    CHECK_EQ(js::str(restored.workingProfile(), "profileId"), id);
    CHECK(restored.workingProfile()["cameras"][0]["positionMetersFRD"] == custom["cameras"][0]["positionMetersFRD"]);
    CHECK(restored.coordinator().ownership() == Ownership::Observing);
    seed.panel("CreateProfile", {{"name", "Alternate A320"}, {"forAircraft", true}});
    CHECK_EQ(js::str(seed.app.workingProfile(), "name"), std::string("Alternate A320"));
    CHECK_EQ(seed.app.workingProfile()["cameras"].size(), std::size_t{12});
}

TEST_CASE("module: native mouse blocking aggregates panels and expires with visibility or leases") {
    ModuleRig m; m.flight();
    m.panel("Hello", {{"surface", "main"}});
    m.panel("Hello", {{"surface", "mini"}}, "mini-1");
    m.panel("CreateProfile", {{"name", "Mouse"}, {"forAircraft", true}});
    m.panel("QualificationStart");
    const auto pilot = js::str(m.app.workingProfile(), "defaultCameraId");
    m.panel("ActivateCamera", {{"cameraId", pilot}});
    m.app.onEvent(be::CameraStatus{SdkAvailability::Acquired, false}, m.t); m.frame();
    m.app.onEvent(be::NativeMouseMapping{true}, m.t);
    const auto drag = [&] {
        m.app.onEvent(be::NativeMouseButton{true}, m.t);
        m.app.onEvent(be::NativeMouseAxis{true, 8192}, m.t);
        m.frame(90);
        m.app.onEvent(be::NativeMouseButton{false}, m.t);
    };
    m.panel("PointerOverPanel", {{"over", true}});
    m.panel("PointerOverPanel", {{"over", false}}, "mini-1");
    drag(); CHECK_NEAR(m.app.coordinator().engine().look().headingDeg, 0, 1e-9);
    m.panel("RenewLease", {{"visible", false}}); m.frame();
    drag(); CHECK_NEAR(m.app.coordinator().engine().look().headingDeg, 1.5, 1e-9);
    m.panel("PointerOverPanel", {{"over", true}}, "mini-1");
    drag(); CHECK_NEAR(m.app.coordinator().engine().look().headingDeg, 1.5, 1e-9);
    m.frame(400); // no live UI lease can leave native mouse permanently blocked
    drag(); CHECK_NEAR(m.app.coordinator().engine().look().headingDeg, 3, 1e-9);
    CHECK(m.app.coordinator().ownership() == Ownership::Active);
}

TEST_CASE("module: native mouse stays dormant through loading and acquisition, suspends and releases") {
    ModuleRig m;
    m.flight("SimObjects\\Airplanes\\asobo_c172sp_g1000\\aircraft.cfg");
    m.panel("Hello", {{"surface", "main"}});
    m.app.onEvent(be::FlightLoaded{"test.flt"}, m.t); m.frame(180);
    CHECK(m.services.mouseEnableChanges.empty());
    m.panel("QualificationStart");
    m.panel("ActivateCamera", {{"cameraId", js::str(m.app.workingProfile(), "defaultCameraId")}}); m.frame();
    CHECK(m.services.mouseEnableChanges.empty()); // pending acquire is not enough
    m.app.onEvent(be::CameraStatus{SdkAvailability::Acquired, false}, m.t); m.frame();
    CHECK(m.services.nativeMouseEnabled);
    CHECK_EQ(m.services.mouseEnableChanges.size(), std::size_t{1});
    m.frame(120); CHECK_EQ(m.services.mouseEnableChanges.size(), std::size_t{1});
    m.app.onEvent(be::Paused{true}, m.t); m.frame(); CHECK(!m.services.nativeMouseEnabled);
    m.app.onEvent(be::Paused{false}, m.t); m.frame(); CHECK(m.services.nativeMouseEnabled);
    m.app.onEvent(be::CameraStatus{SdkAvailability::Acquired, true}, m.t); m.frame();
    CHECK(!m.services.nativeMouseEnabled); // native simulator takeover
    m.app.onEvent(be::CameraStatus{SdkAvailability::Acquired, false}, m.t); m.frame();
    m.panel("ReleaseCamera"); m.frame(); CHECK(!m.services.nativeMouseEnabled);
    m.app.onEvent(be::FlightLoaded{"another.flt"}, m.t); m.frame(); CHECK(!m.services.nativeMouseEnabled);
    m.app.shutdown(m.t); CHECK(!m.services.nativeMouseEnabled);
}

TEST_CASE("module: wheel bindings respect pause, text focus and cleared mappings across reload") {
    ModuleRig m; m.flight(); m.panel("Hello", {{"surface", "main"}});
    m.panel("CreateProfile", {{"name", "Movement"}, {"forAircraft", true}});
    m.panel("QualificationStart");
    m.panel("ActivateCamera", {{"cameraId", js::str(m.app.workingProfile(), "defaultCameraId")}});
    m.app.onEvent(be::CameraStatus{SdkAvailability::Acquired, false}, m.t); m.frame();
    const auto zoom = static_cast<std::size_t>(std::find(m.services.mapped.begin(),m.services.mapped.end(),"sim:ZOOM_IN")-m.services.mapped.begin());
    CHECK(zoom < m.services.mapped.size());
    const auto pulse = [&] { m.app.onEvent(be::InputEvent{zoom,true,1,false},m.t); };
    pulse(); CHECK(m.app.coordinator().engine().look().fovDeltaRad < 0);
    const double offset=m.app.coordinator().engine().look().fovDeltaRad;
    m.app.onEvent(be::Paused{true},m.t); pulse();
    CHECK_NEAR(m.app.coordinator().engine().look().fovDeltaRad,offset,1e-9);
    m.app.onEvent(be::Paused{false},m.t);
    m.panel("TextFocus",{{"focused",true}}); pulse();
    CHECK_NEAR(m.app.coordinator().engine().look().fovDeltaRad,offset,1e-9);
    m.panel("TextFocus",{{"focused",false}});
    auto bindings=fscs::profiles::defaultBindingsDocument(); bindings["bindings"]=json::array();
    m.panel("UpdateDraft",{{"ops",{{{"op","setBindings"},{"bindings",bindings}}}}},"main-1",m.app.draftRevision());
    CHECK(m.services.mapped.empty()); // No hidden WASD fallback.
    m.panel("CommitChanges");
    CHECK(m.app.repository().committed().bindings["bindings"].empty());
    FakeBackend camera; FakeServices services;
    ModuleApp reloaded{camera,services,m.storage,"boot-reloaded","0.1.0-test"}; reloaded.start(0);
    CHECK(services.mapped.empty());
    CHECK(reloaded.repository().committed().bindings["bindings"].empty());
}

TEST_CASE("module: airport preview saves separate files, loads one nearby tree and preserves aircraft edits") {
    ModuleRig m; m.flight();m.panel("Hello",{{"surface","main"}});
    m.panel("CreateProfile",{{"name","Aircraft"},{"forAircraft",true}});m.drain();
    const auto aircraft=m.app.workingProfile();
    m.app.onEvent(be::AircraftPosition{40,-90,100},m.t);
    for(const auto& code:{std::string("KAAA"),std::string("KBBB")}) {
        m.panel("PreviewAirportSource",{{"facility",airportFixture(code,code=="KAAA"?40:40.1)}});
        auto preview=m.lastEvent("AirportPreview")["payload"]["profile"];CHECK(preview.is_object());
        json ids=json::array();for(auto& c:preview["cameras"])ids.push_back(c["id"]);
        auto request=m.panel("SaveAirportPreview",{{"icao",code},{"cameraIds",ids}});
        CHECK_EQ(js::str(m.ackFor(request),"status"),std::string("Pending"));
    }
    CHECK_EQ(m.app.repository().committed().profiles.size(),std::size_t{3});
    CHECK_EQ(m.app.workingProfile(),aircraft);
    bool aFile=false,bFile=false;for(auto& [file,bytes]:m.storage.files)for(auto& [mirror,doc]:fscs::profiles::aircraftProfileFiles(js::parse(bytes))){aFile=aFile||mirror.find("fscs-airport-KAAA.json")!=std::string::npos;bFile=bFile||mirror.find("fscs-airport-KBBB.json")!=std::string::npos;}
    CHECK(aFile);CHECK(bFile);
    m.panel("RequestSnapshot");auto snap=m.lastEvent("Snapshot")["payload"];
    CHECK_EQ(snap["airports"]["loaded"],json("KAAA"));CHECK_EQ(snap["airports"]["nearby"].size(),std::size_t{2});
    CHECK_EQ(snap["working"]["profile"]["cameras"].size(),aircraft["cameras"].size()+12);
    auto cam=snap["working"]["profile"]["cameras"].back();CHECK(snap["working"]["hasCommittedVersion"][js::str(cam,"id")].get<bool>());
    cam["name"]="My tower";
    auto edit=m.panel("UpdateDraft",{{"ops",{{{"op","setCamera"},{"camera",cam}}}}},"main-1",m.app.draftRevision());
    CHECK_EQ(js::str(m.ackFor(edit),"status"),std::string("Completed"));CHECK(m.app.dirty());
    CHECK_EQ(m.app.workingProfile(),aircraft);
    m.panel("SelectAirport",{{"icao","KBBB"}});m.drain();
    m.panel("CommitChanges");CHECK_EQ(js::str(m.lastEvent("CommitCompleted")["payload"],"status"),std::string("Committed"));
    CHECK(!m.app.dirty());
    m.panel("SelectAirport",{{"icao","KAAA"}});m.drain();m.panel("RequestSnapshot");snap=m.lastEvent("Snapshot")["payload"];
    CHECK_EQ(snap["working"]["profile"]["cameras"].back()["name"],json("My tower"));
    // Crossing from world scope into aircraft scope must fail atomically.
    auto cats=snap["working"]["profile"]["categories"];auto airportCat=cats.back();cats.back()["cameraIds"]=json::array();cats[0]["cameraIds"].push_back(cam["id"]);
    auto move=m.panel("UpdateDraft",{{"ops",{{{"op","setCategories"},{"categories",cats}}}}},"main-1",m.app.draftRevision());
    CHECK_EQ(js::str(m.ackFor(move),"status"),std::string("Rejected"));CHECK(!m.app.dirty());
    m.app.onEvent(be::AircraftPosition{42,-90,100},m.t);m.frame(121);m.panel("RequestSnapshot");snap=m.lastEvent("Snapshot")["payload"];
    CHECK_EQ(snap["airports"]["loaded"],json(""));CHECK_EQ(snap["working"]["profile"]["cameras"].size(),aircraft["cameras"].size());
}

TEST_CASE("module: airport facility requests complete independently and time out without camera writes") {
    ModuleRig m;m.flight();m.panel("Hello",{{"surface","main"}});m.drain();
    auto req=m.panel("PreviewAirports",{{"codes",{"KAAA","KBBB","!"}}});CHECK_EQ(js::str(m.ackFor(req),"status"),std::string("Accepted"));
    CHECK_EQ(m.services.airportRequests.size(),std::size_t{2});
    m.app.onEvent(be::AirportFacility{m.services.airportRequests[0].second,airportFixture(),""},m.t);
    CHECK(m.lastEvent("AirportPreview")["payload"]["profile"].is_object());
    m.frame(1202);auto timeout=m.lastEvent("AirportPreview")["payload"];
    CHECK_EQ(timeout["icao"],json("KBBB"));CHECK(!js::str(timeout,"error").empty());
    CHECK_EQ(m.camera.count("submit"),std::size_t{0});
}

TEST_CASE("module: nearby airport uses scenery ICAO without guessing prefixes or changing profiles") {
    ModuleRig m;m.flight();m.panel("Hello",{{"surface","main"}});m.panel("RequestSnapshot");
    const auto before=m.lastEvent("Snapshot")["payload"]["working"];
    m.app.onEvent(be::AircraftPosition{28.4294,-81.309,30},m.t);
    m.app.onEvent(be::AirportList{json::array({{{"icao","MCO"},{"region","K7"},{"lat",28.4294},{"lon",-81.309},{"altitude",30}},
       {{"icao","LFPG"},{"region","LF"},{"lat",49.01},{"lon",2.55},{"altitude",100}},
       {{"icao","29FL"},{"region","K7"},{"lat",28.5},{"lon",-81.4},{"altitude",30}}}),true},m.t);
    m.app.onEvent(be::AirportIdentity{"MCO","K7","KMCO",28.4294,-81.309},m.t);
    m.panel("RequestSnapshot");auto snap=m.lastEvent("Snapshot")["payload"];
    CHECK_EQ(snap["airports"]["facilities"][0]["icao"],json("KMCO"));
    CHECK_EQ(snap["working"],before);
    // A different facility with the same short identifier cannot rename this one.
    m.app.onEvent(be::AirportIdentity{"29FL","K7","K29FL",40,-90},m.t);
    m.panel("RequestSnapshot");snap=m.lastEvent("Snapshot")["payload"];
    bool local=false,international=false;for(const auto& a:snap["airports"]["facilities"]){local=local||a["icao"]=="29FL";international=international||a["icao"]=="LFPG";}
    CHECK(local);CHECK(international);
}

TEST_CASE("module: Ctrl S bakes manual movement and commits all changes once per key press") {
    ModuleRig m;m.flight();m.panel("Hello",{{"surface","main"}});m.panel("CreateProfile",{{"name","Save views"},{"forAircraft",true}});
    m.panel("QualificationStart");const auto id=js::str(m.app.workingProfile(),"defaultCameraId");m.panel("ActivateCamera",{{"cameraId",id}});m.app.onEvent(be::CameraStatus{SdkAvailability::Acquired,false},m.t);m.frame();
    const auto index=[&](const std::string& key){return static_cast<std::size_t>(std::find(m.services.mapped.begin(),m.services.mapped.end(),key)-m.services.mapped.begin());};
    const auto move=index("W"),save=index("VK_LCONTROL+S");CHECK(save<m.services.mapped.size());
    m.app.onEvent(be::InputEvent{move,true},m.t);m.frame(60);m.app.onEvent(be::InputEvent{move,false},m.t);m.frame(90);
    const auto position=m.app.coordinator().engine().sample().pose.positionFRD;
    CHECK(position.x>.1);m.app.onEvent(be::InputEvent{save,true},m.t);m.frame();
    CHECK_NEAR(m.app.workingProfile()["cameras"][0]["positionMetersFRD"][0].get<double>(),position.x,.001);CHECK(!m.app.dirty());
    CHECK_NEAR(m.app.coordinator().engine().look().translationHeadingFrame.length(),0,1e-9);
    const auto transaction=m.app.repository().committed().txn;
    m.app.onEvent(be::InputEvent{save,true},m.t);m.frame();CHECK_EQ(m.app.repository().committed().txn,transaction);
    m.app.onEvent(be::InputEvent{save,false},m.t);
    auto bindings=fscs::profiles::defaultBindingsDocument();bindings["bindings"].push_back({{"action","toggleHeadTracking"},{"input",{{"kind","key"},{"definition","T"}}}});
    m.panel("UpdateDraft",{{"ops",{{{"op","setBindings"},{"bindings",bindings}}}}},"main-1",m.app.draftRevision());
    const auto legacyPolicy=m.app.workingProfile()["cameras"][0]["trackingPolicy"];
    m.app.onEvent(be::InputEvent{index("T"),true},m.t);m.frame();CHECK_EQ(m.app.workingProfile()["cameras"][0]["trackingPolicy"],legacyPolicy);CHECK(m.camera.tracking==true);
    m.panel("RequestSnapshot");CHECK(m.lastEvent("Snapshot")["payload"]["working"]["settings"]["host"]["globalHeadTrackingEnabled"].get<bool>());
}
TEST_CASE("module: airport auto switch stays on during manual movement and resumes after dwell") {
    ModuleRig m;m.flight();m.panel("Hello",{{"surface","main"}});m.panel("CreateProfile",{{"name","Airport switching"},{"forAircraft",true}});
    m.app.onEvent(be::AircraftPosition{40,-90,100},m.t);
    m.panel("PreviewAirportSource",{{"facility",airportFixture()}});auto preview=m.lastEvent("AirportPreview")["payload"]["profile"];
    json ids=json::array();for(auto& cam:preview["cameras"])ids.push_back(cam["id"]);
    m.panel("SaveAirportPreview",{{"icao","KAAA"},{"cameraIds",ids}});m.panel("QualificationStart");
    auto first=preview["cameras"][0],second=preview["cameras"][1];
    m.panel("ActivateCamera",{{"cameraId",first["id"]}});m.app.onEvent(be::CameraStatus{SdkAvailability::Acquired,false},m.t);m.frame();
    auto firstPos=first["positionMetersFRD"];const auto firstWorld=fscs::profiles::airport::world({40,-90,100},{firstPos[0],firstPos[1],firstPos[2]});
    m.app.onEvent(be::AircraftPosition{firstWorld.lat,firstWorld.lon,firstWorld.altitude},m.t);
    CHECK_EQ(js::str(m.ackFor(m.panel("SetAirportAuto",{{"enabled",true}})),"status"),std::string("Completed"));
    auto p=second["positionMetersFRD"];const auto near=fscs::profiles::airport::world({40,-90,100},{p[0],p[1],p[2]});
    for(int i=0;i<120;++i){m.app.onEvent(be::AircraftPosition{near.lat,near.lon,near.altitude},m.t);m.frame();}
    CHECK_EQ(m.app.coordinator().activeCameraId(),first["id"].get<std::string>());
    for(int i=0;i<100;++i){m.app.onEvent(be::AircraftPosition{near.lat,near.lon,near.altitude},m.t);m.frame();}
    CHECK_EQ(m.app.coordinator().activeCameraId(),second["id"].get<std::string>());
    auto move=static_cast<std::size_t>(std::find(m.services.mapped.begin(),m.services.mapped.end(),"W")-m.services.mapped.begin());m.app.onEvent(be::InputEvent{move,true},m.t);m.frame();
    m.panel("RequestSnapshot");CHECK(m.lastEvent("Snapshot")["payload"]["airports"]["autoSwitch"].get<bool>());
    for(int i=0;i<240;++i){m.app.onEvent(be::AircraftPosition{firstWorld.lat,firstWorld.lon,firstWorld.altitude},m.t);m.frame();}
    CHECK_EQ(m.app.coordinator().activeCameraId(),second["id"].get<std::string>());
    m.app.onEvent(be::InputEvent{move,false},m.t);
    for(int i=0;i<220;++i){m.app.onEvent(be::AircraftPosition{firstWorld.lat,firstWorld.lon,firstWorld.altitude},m.t);m.frame();}
    CHECK_EQ(m.app.coordinator().activeCameraId(),first["id"].get<std::string>());
}

TEST_CASE("module: global airport auto acquires nearest view from released or cockpit camera") {
    ModuleRig m;m.flight();m.panel("Hello",{{"surface","main"}});m.panel("CreateProfile",{{"name","Global auto"},{"forAircraft",true}});
    const auto pilot=js::str(m.app.workingProfile(),"defaultCameraId");
    CHECK_EQ(js::str(m.ackFor(m.panel("SetAirportAuto",{{"enabled",true}})),"status"),std::string("Rejected"));
    m.app.onEvent(be::AircraftPosition{40,-90,100},m.t);
    m.panel("PreviewAirportSource",{{"facility",airportFixture()}});auto preview=m.lastEvent("AirportPreview")["payload"]["profile"];
    json ids=json::array();for(auto& cam:preview["cameras"])ids.push_back(cam["id"]);
    m.panel("SaveAirportPreview",{{"icao","KAAA"},{"cameraIds",ids}});
    auto target=preview["cameras"][1],pose=target["positionMetersFRD"];
    const auto near=fscs::profiles::airport::world({40,-90,100},{pose[0],pose[1],pose[2]});
    m.app.onEvent(be::AircraftPosition{near.lat,near.lon,near.altitude},m.t);
    CHECK_EQ(js::str(m.ackFor(m.panel("SetAirportAuto",{{"enabled",true}})),"status"),std::string("Completed"));
    m.frame();m.panel("RequestSnapshot");CHECK(m.lastEvent("Snapshot")["payload"]["airports"]["autoSwitch"].get<bool>());
    m.app.onEvent(be::CameraStatus{SdkAvailability::Acquired,false},m.t);m.frame();
    CHECK_EQ(m.app.coordinator().activeCameraId(),target["id"].get<std::string>());
    m.panel("SetAirportAuto",{{"enabled",false}});m.panel("ActivateCamera",{{"cameraId",pilot}});m.frame();
    CHECK_EQ(m.app.coordinator().activeCameraId(),pilot);
    CHECK_EQ(js::str(m.ackFor(m.panel("SetAirportAuto",{{"enabled",true}})),"status"),std::string("Completed"));
    CHECK_EQ(m.app.coordinator().activeCameraId(),target["id"].get<std::string>());
    m.panel("SetAirportAuto",{{"enabled",false}});m.frame(181);
    CHECK_EQ(js::str(m.ackFor(m.panel("SetAirportAuto",{{"enabled",true}})),"status"),std::string("Rejected"));
}

TEST_CASE("module: panic binding with panels closed stops airport auto switch and stays released") {
    ModuleRig m;m.flight();m.panel("Hello",{{"surface","main"}});m.panel("CreateProfile",{{"name","Panic"},{"forAircraft",true}});
    m.app.onEvent(be::AircraftPosition{40,-90,100},m.t);
    m.panel("PreviewAirportSource",{{"facility",airportFixture()}});auto preview=m.lastEvent("AirportPreview")["payload"]["profile"];
    json ids=json::array();for(auto& cam:preview["cameras"])ids.push_back(cam["id"]);
    m.panel("SaveAirportPreview",{{"icao","KAAA"},{"cameraIds",ids}});
    auto pose=preview["cameras"][1]["positionMetersFRD"];
    const auto near=fscs::profiles::airport::world({40,-90,100},{pose[0],pose[1],pose[2]});
    m.app.onEvent(be::AircraftPosition{near.lat,near.lon,near.altitude},m.t);
    CHECK_EQ(js::str(m.ackFor(m.panel("SetAirportAuto",{{"enabled",true}})),"status"),std::string("Completed"));
    m.app.onEvent(be::CameraStatus{SdkAvailability::Acquired,false},m.t);m.frame();
    CHECK(m.app.coordinator().ownership()==Ownership::Active);
    m.panel("TextFocus",{{"focused",true}});  // a focused text field must not block the panic binding
    m.drain();
    const auto panic=static_cast<std::size_t>(std::find(m.services.mapped.begin(),m.services.mapped.end(),"VK_LCONTROL+VK_LMENU+X")-m.services.mapped.begin());
    CHECK(panic<m.services.mapped.size());
    m.app.onEvent(be::InputEvent{panic,true},m.t);m.app.onEvent(be::InputEvent{panic,false},m.t);
    auto event=m.lastEvent("PanicReleased");
    CHECK(event["payload"]["airportAutoStopped"].get<bool>());
    CHECK(m.app.coordinator().ownership()==Ownership::Releasing);
    m.app.onEvent(be::CameraStatus{SdkAvailability::NotAcquired,false},m.t);
    const auto acquires=m.camera.count("acquire");
    for(int i=0;i<300;++i){m.app.onEvent(be::AircraftPosition{near.lat,near.lon,near.altitude},m.t);m.frame();}
    CHECK(m.app.coordinator().ownership()==Ownership::Observing);
    CHECK_EQ(m.camera.count("acquire"),acquires);
    m.panel("RequestSnapshot");CHECK(!m.lastEvent("Snapshot")["payload"]["airports"]["autoSwitch"].get<bool>());
    // Pressing it again changes nothing and still reports.
    m.app.onEvent(be::InputEvent{panic,true},m.t);m.app.onEvent(be::InputEvent{panic,false},m.t);
    event=m.lastEvent("PanicReleased");CHECK(!event["payload"]["airportAutoStopped"].get<bool>());
    CHECK(m.app.coordinator().ownership()==Ownership::Observing);
}

TEST_CASE("module: auto switch is shared across camera selections panels and mouse look") {
    ModuleRig m;m.flight();m.panel("Hello",{{"surface","main"}});m.panel("Hello",{{"surface","mini"}},"mini-1");
    m.panel("CreateProfile",{{"name","Shared auto"},{"forAircraft",true}});
    const auto pilot=js::str(m.app.workingProfile(),"defaultCameraId");
    m.app.onEvent(be::AircraftPosition{40,-90,100},m.t);
    m.panel("PreviewAirportSource",{{"facility",airportFixture()}});const auto preview=m.lastEvent("AirportPreview")["payload"]["profile"];
    json ids=json::array();for(const auto& c:preview["cameras"])ids.push_back(c["id"]);
    m.panel("SaveAirportPreview",{{"icao","KAAA"},{"cameraIds",ids}});
    const auto camera=preview["cameras"][1],pose=camera["positionMetersFRD"];
    const auto near=fscs::profiles::airport::world({40,-90,100},{pose[0],pose[1],pose[2]});
    const auto frames=[&](int count){for(int i=0;i<count;++i){m.app.onEvent(be::AircraftPosition{near.lat,near.lon,near.altitude},m.t);m.frame();}};
    const auto enabled=[&](const std::string& panel){m.panel("RequestSnapshot",json::object(),panel);return m.lastEvent("Snapshot")["payload"]["airports"]["autoSwitch"].get<bool>();};
    frames(1);m.panel("SetAirportAuto",{{"enabled",true}},"mini-1");
    m.app.onEvent(be::CameraStatus{SdkAvailability::Acquired,false},m.t);frames(1);
    CHECK(enabled("main-1"));CHECK(enabled("mini-1"));
    m.panel("ActivateCamera",{{"cameraId",pilot}});frames(1);
    CHECK(enabled("main-1"));CHECK_EQ(m.app.coordinator().activeCameraId(),pilot);
    frames(120);CHECK_EQ(m.app.coordinator().activeCameraId(),pilot);
    frames(100);CHECK_EQ(m.app.coordinator().activeCameraId(),camera["id"].get<std::string>());
    m.panel("ActivateCamera",{{"cameraId",preview["cameras"][0]["id"]}},"mini-1");frames(1);
    m.app.onEvent(be::NativeMouseButton{true},m.t);frames(240);
    CHECK(enabled("main-1"));CHECK_EQ(m.app.coordinator().activeCameraId(),preview["cameras"][0]["id"].get<std::string>());
    m.app.onEvent(be::NativeMouseButton{false},m.t);frames(220);
    CHECK_EQ(m.app.coordinator().activeCameraId(),camera["id"].get<std::string>());
    m.panel("ReleaseCamera");frames(240);CHECK(enabled("mini-1"));CHECK(m.app.coordinator().ownership()!=Ownership::Active);
    m.panel("SetAirportAuto",{{"enabled",false}},"main-1");CHECK(!enabled("mini-1"));
    CHECK(!m.app.workingProfile()["cameras"][0].contains("autoSwitch"));
}

TEST_CASE("module: export selected saved profile leaves another profile's working draft intact") {
    ModuleRig m; m.flight();
    m.panel("CreateProfile", {{"name", "First aircraft views"}, {"forAircraft", true}});
    const auto first = m.app.workingProfile();
    const std::string firstId = js::str(first, "profileId");
    m.panel("CreateProfile", {{"name", "Second aircraft views"}, {"forAircraft", true}});
    const std::string secondId = js::str(m.app.workingProfile(), "profileId");
    auto camera = m.app.workingProfile()["cameras"][0];
    camera["name"] = "Unsaved camera name";
    m.panel("UpdateDraft", {{"ops", {{{"op", "setCamera"}, {"camera", camera}}}}}, "main-1", m.app.draftRevision());
    CHECK(m.app.dirty());
    auto saved = m.ackFor(m.panel("ExportProfile", {{"profileId", firstId}, {"working", true}}));
    CHECK_EQ(js::str(saved, "status"), std::string("Completed"));
    CHECK_EQ(js::str(saved["result"], "label"), std::string("saved"));
    CHECK(js::parse(js::str(saved["result"], "code"))["profile"] == first);
    CHECK_EQ(js::str(m.app.workingProfile(), "profileId"), secondId);
    CHECK(m.app.dirty());
    auto draft = m.ackFor(m.panel("ExportProfile", {{"profileId", secondId}, {"working", true}}));
    CHECK_EQ(js::str(draft["result"], "label"), std::string("working copy"));
    const auto draftDoc = js::parse(js::str(draft["result"], "code"));
    CHECK(draftDoc["workingCopy"].get<bool>());
    CHECK_EQ(js::str(draftDoc["profile"]["cameras"][0], "name"), std::string("Unsaved camera name"));
    saved = m.ackFor(m.panel("ExportProfile", {{"profileId", secondId}, {"working", false}}));
    CHECK_EQ(js::str(saved["result"], "label"), std::string("saved"));
    CHECK(js::str(js::parse(js::str(saved["result"], "code"))["profile"]["cameras"][0], "name") != "Unsaved camera name");
    CHECK_EQ(js::str(m.ackFor(m.panel("ExportProfile", {{"profileId", "missing"}})), "status"), std::string("Rejected"));
    CHECK(m.app.dirty());
}

TEST_CASE("module: imported profile is persisted as a separate copy with a report and invalid imports preserve data") {
    ModuleRig m; m.flight();
    m.panel("CreateProfile", {{"name", "Shared views"}, {"forAircraft", true}});
    const auto original = m.app.workingProfile();
    const auto originalId = js::str(original, "profileId");
    const auto exportAck = m.ackFor(m.panel("ExportProfile", {{"profileId", originalId}, {"working", false}}));
    const auto code = js::str(exportAck["result"], "code");
    const auto request = m.panel("ImportProfile", {{"code", code}});
    std::string importedId;
    bool pending = false, committed = false;
    for (const auto& message : m.drain()) {
        if (js::str(message, "type") == "ack" && js::str(message, "requestId") == request) {
            pending = js::str(message, "status") == "Pending";
            importedId = js::str(message["result"], "profileId");
            CHECK(message["result"]["report"]["matchesLoadedAircraft"].get<bool>());
            CHECK_EQ(js::str(message["result"]["report"], "name"), std::string("Shared views"));
        }
        if (js::str(message, "name") == "CommitCompleted" && js::str(message["payload"], "requestId") == request)
            committed = js::str(message["payload"], "status") == "Committed";
    }
    CHECK(pending); CHECK(committed);
    CHECK(!importedId.empty()); CHECK(importedId != originalId);
    const auto& profiles = m.app.repository().committed().profiles;
    CHECK_EQ(profiles.size(), std::size_t{2});
    CHECK(profiles.at(originalId).current == original);
    const auto& imported = profiles.at(importedId).current;
    CHECK(imported["cameras"][0]["id"] != original["cameras"][0]["id"]);
    CHECK_EQ(js::str(imported, "name"), std::string("Shared views"));
    CHECK_EQ(js::str(m.app.workingProfile(), "profileId"), originalId);
    CHECK_EQ(js::str(m.ackFor(m.panel("ImportProfile", {{"code", "invalid profile text"}})), "status"), std::string("Rejected"));
    CHECK_EQ(m.app.repository().committed().profiles.size(), std::size_t{2});
    m.storage.failNextWrite = true;
    m.panel("ImportProfile", {{"code", code}});
    const auto failed = m.lastEvent("CommitCompleted");
    CHECK_EQ(js::str(failed["payload"], "status"), std::string("Failed"));
    CHECK_EQ(m.app.repository().committed().profiles.size(), std::size_t{2});
    FakeBackend camera; FakeServices services;
    ModuleApp restarted(camera, services, m.storage, "import-restart", "test");
    restarted.start(0);
    CHECK_EQ(restarted.repository().committed().profiles.size(), std::size_t{2});
    CHECK(restarted.repository().committed().profiles.at(importedId).current == imported);
}

TEST_CASE("module: cockpit edits cannot enable aircraft tracking but retain head tracking") {
    ModuleRig m; m.flight();
    m.panel("CreateProfile", {{"name", "Cockpit"}, {"forAircraft", true}});
    auto cam = m.app.workingProfile()["cameras"][0];
    cam["aircraftTracking"] = "both";
    cam["trackingPolicy"] = "on";
    const auto request = m.panel("UpdateDraft", {{"ops", {{{"op", "setCamera"}, {"camera", cam}}}}}, "main-1", m.app.draftRevision());
    CHECK_EQ(js::str(m.ackFor(request), "status"), std::string("Completed"));
    CHECK_EQ(m.app.workingProfile()["cameras"][0]["aircraftTracking"], json("off"));
    CHECK_EQ(m.app.workingProfile()["cameras"][0]["trackingPolicy"], json("on"));
    m.panel("CommitChanges");
    const auto& stored = m.app.repository().committed().profiles.begin()->second.current;
    CHECK_EQ(stored["cameras"][0]["aircraftTracking"], json("off"));
    CHECK_EQ(stored["cameras"][0]["trackingPolicy"], json("on"));
}

TEST_CASE("module: Shift boost survives simulator input delivery and logical movement diagnostics omit key strings") {
    auto run = [](const char* modifier, const char* movement) {
        ModuleRig m; m.flight();
        m.panel("CreateProfile", {{"name", "Movement test"}, {"forAircraft", true}});
        const auto camera = js::str(m.app.workingProfile()["cameras"][0], "id");
        m.panel("ActivateCamera", {{"cameraId", camera}});
        m.app.onEvent(be::CameraStatus{SdkAvailability::Acquired, false}, m.t);
        m.frame(2);
        const auto press = [&](const std::string& definition, bool down) {
            const auto it = std::find(m.services.mapped.begin(), m.services.mapped.end(), definition);
            CHECK(it != m.services.mapped.end());
            m.app.onEvent(be::InputEvent{static_cast<std::size_t>(it - m.services.mapped.begin()), down, down ? 1u : 0u, false}, m.t);
        };
        if (*modifier) press(modifier, true);
        press(movement, true);
        m.frame(120);
        const auto distance = m.app.coordinator().engine().look().translationHeadingFrame.length();
        CHECK(distance > .5);
        press("w", false); // Also releases a shifted/uppercase alias hold.
        if (*modifier) press(modifier, false);
        m.frame(240);
        const auto stopped = m.app.coordinator().engine().look().translationHeadingFrame.length();
        m.frame(120);
        CHECK_NEAR(m.app.coordinator().engine().look().translationHeadingFrame.length(), stopped, 1e-9);
        const auto log = m.storage.files["\\work\\fscs-diagnostics.log"];
        CHECK(log.find("movement {") != std::string::npos);
        CHECK(log.find("VK_SHIFT") == std::string::npos);
        CHECK(log.find("VK_LSHIFT") == std::string::npos);
        CHECK(log.find("VK_RSHIFT") == std::string::npos);
        if (*modifier || std::string(movement).find('+') != std::string::npos)
            CHECK(log.find("\"fast\":true") != std::string::npos);
        CHECK(log.find("\"fast\":false") != std::string::npos);
        m.app.onEvent(be::InputMappingStatus{false, m.services.mapped.size(), 1, 99}, m.t);
        m.frame(121);
        CHECK(m.storage.files["\\work\\fscs-diagnostics.log"].find("input mapping result") != std::string::npos);
        CHECK(m.app.coordinator().ownership() == Ownership::Active);
        return distance;
    };
    const auto normal = run("", "W");
    CHECK_NEAR(run("VK_LSHIFT", "w"), normal * 4, 1e-9);
    CHECK_NEAR(run("VK_RSHIFT", "W"), normal * 4, 1e-9);
    CHECK_NEAR(run("", "VK_LSHIFT+w"), normal * 4, 1e-9);
    CHECK_NEAR(run("", "VK_RSHIFT+W"), normal * 4, 1e-9);
}

TEST_CASE("module: shortcut save announces once only after successful storage and to one live panel") {
    ModuleRig m; m.flight();
    m.panel("Hello", {{"surface", "main"}}, "main-1");
    m.panel("Hello", {{"surface", "mini"}}, "mini-1");
    m.panel("CreateProfile", {{"name", "Saved announcement"}, {"forAircraft", true}});
    const auto save = static_cast<std::size_t>(std::find(m.services.mapped.begin(), m.services.mapped.end(), "VK_LCONTROL+S") - m.services.mapped.begin());
    CHECK(save < m.services.mapped.size());
    auto announcements = [&]() {
        std::vector<json> result;
        for (auto& event : m.drain()) if (js::str(event, "name") == "CamerasSaved") result.push_back(event);
        return result;
    };
    auto key = [&](bool down) { m.app.onEvent(be::InputEvent{save, down}, m.t); m.frame(); };
    m.drain(); m.storage.deferred = true;
    key(true);
    CHECK(announcements().empty()); // Disk write/readback has not completed.
    key(true); // OS repeat while still held does not enqueue a second save.
    CHECK(announcements().empty());
    m.storage.runDeferred();
    auto spoken = announcements();
    CHECK_EQ(spoken.size(), std::size_t{1});
    CHECK_EQ(js::str(spoken[0], "to"), std::string("main-1"));
    CHECK(js::str(spoken[0]["payload"], "requestId").rfind("save-views-", 0) == 0);
    m.storage.deferred = false;
    key(true); CHECK(announcements().empty());
    key(false);
    auto edited = m.app.workingProfile()["cameras"][0]; edited["name"] = "Unsaved announcement edit";
    m.panel("UpdateDraft", {{"ops", {{{"op", "setCamera"}, {"camera", edited}}}}}, "main-1", m.app.draftRevision());
    m.storage.failNextWrite = true; key(true);
    CHECK(announcements().empty()); // A failed transaction must never speak success.
    key(false); m.panel("CommitChanges"); CHECK(announcements().empty()); // Ordinary UI save is distinct.
    m.panel("RenewLease", {{"visible", false}}, "main-1");
    m.panel("RenewLease", {{"visible", true}}, "mini-1"); m.drain();
    key(true); spoken = announcements();
    CHECK_EQ(spoken.size(), std::size_t{1});
    CHECK_EQ(js::str(spoken[0], "to"), std::string("mini-1"));
    key(false); m.frame(400); m.drain();
    key(true); CHECK(announcements().empty()); // No lapsed panel may speak.
}
TEST_CASE("module: folder profile import lists JSON files and validates before committing a copy") {
    ModuleRig m;
    m.flight();
    m.panel("Hello", {{"surface", "main"}});
    m.panel("CreateProfile", {{"name", "Original"}, {"forAircraft", true}});
    const auto original = m.app.workingProfile();
    const auto originalId = js::str(original, "profileId");
    const std::string prefix = fscs::profiles::kProfileImportFolder;
    m.storage.files[prefix + "test.JSON"] = std::string("\xEF\xBB\xBF") + fscs::profiles::exportProfileCode(original, false);
    m.storage.files[prefix + "bad.json"] = "not json";
    m.storage.files[prefix + "ignored.txt"] = "not a profile";
    m.storage.files[prefix + "nested\\outside.json"] = "not a direct child";
    m.drain();
    auto listing = m.ackFor(m.panel("ListImportFiles"));
    CHECK_EQ(js::str(listing, "status"), std::string("Completed"));
    CHECK_EQ(listing["result"]["files"].size(), std::size_t{2});
    CHECK(!js::boolean(listing["result"], "nativePicker", true));
    CHECK(js::str(listing["result"], "folder").find("work\\imports") != std::string::npos);
    const auto count = m.app.repository().committed().profiles.size();
    for (const std::string name : {"../outside.json", "..\\outside.json", "C:\\outside.json", "nested/other.json", "bad.json", "missing.json"}) {
        const auto ack = m.ackFor(m.panel("ImportProfileFile", {{"filename", name}}));
        CHECK_EQ(js::str(ack, "status"), std::string("Rejected"));
        CHECK_EQ(m.app.repository().committed().profiles.size(), count);
    }
    m.storage.deferred = true;
    const auto req = m.panel("ImportProfileFile", {{"filename", "test.JSON"}});
    CHECK(m.ackFor(req).is_null());
    m.storage.runDeferred();
    CHECK_EQ(js::str(m.ackFor(req), "status"), std::string("Pending"));
    CHECK_EQ(m.app.repository().committed().profiles.size(), count + 1);
    CHECK_EQ(js::str(m.app.workingProfile(), "profileId"), originalId);
    CHECK_EQ(m.app.workingProfile(), original);
    CHECK_EQ(m.storage.files[prefix + "test.JSON"], std::string("\xEF\xBB\xBF") + fscs::profiles::exportProfileCode(original, false));
}

TEST_CASE("module: X-Camera files are listed with the imports and import as a new profile") {
    ModuleRig m;
    m.flight();
    m.panel("Hello", {{"surface", "main"}});
    m.panel("CreateProfile", {{"name", "Original"}, {"forAircraft", true}});
    const auto original = m.app.workingProfile();
    const auto count = m.app.repository().committed().profiles.size();
    m.storage.xcameraFiles.push_back({"x1", "X-Camera_a319.csv", "ToLissA319", "aircraft", false});
    fscs::profiles::xcamera::Source source;
    source.csv = "Category Name,Camera Name,View ID,X,Y,Z,heading,pitch\nCockpit,Pilot View,1,-0.5,2.0,-12.0,0,351\n";
    source.eyepointBody = fscs::core::Vec3{-0.5, 2.0, -12.0};
    source.modelKey = "toliss a319";
    source.displayName = "ToLiss A319";
    m.storage.xcameraSources["x1"] = source;
    m.drain();
    auto listing = m.ackFor(m.panel("ListImportFiles"));
    CHECK_EQ(js::str(listing, "status"), std::string("Completed"));
    CHECK_EQ(listing["result"]["xcamera"].size(), std::size_t{1});
    CHECK_EQ(js::str(listing["result"]["xcamera"][0], "label"), std::string("X-Camera_a319.csv"));
    CHECK_EQ(js::str(m.ackFor(m.panel("ImportXCameraFile", {{"id", "x9"}})), "status"), std::string("Rejected"));
    CHECK_EQ(js::str(m.ackFor(m.panel("ImportXCameraFile", {{"id", ""}})), "status"), std::string("Rejected"));
    CHECK_EQ(m.app.repository().committed().profiles.size(), count);
    const json ack = m.ackFor(m.panel("ImportXCameraFile", {{"id", "x1"}}));
    CHECK_EQ(js::str(ack, "status"), std::string("Pending"));
    CHECK_EQ(js::str(js::object(js::object(ack, "result"), "report"), "source"), std::string("xcamera"));
    CHECK_EQ(js::str(js::object(js::object(ack, "result"), "report"), "name"), std::string("ToLiss A319 - X-Camera"));
    CHECK_EQ(m.app.repository().committed().profiles.size(), count + 1);
    CHECK_EQ(m.app.workingProfile(), original);
}

TEST_CASE("module: folder import failures preserve saved profiles") {
    ModuleRig m;
    m.flight();
    m.panel("Hello", {{"surface", "main"}});
    m.panel("CreateProfile", {{"name", "Original"}, {"forAircraft", true}});
    const auto original = m.app.workingProfile();
    const std::string path = std::string(fscs::profiles::kProfileImportFolder) + "test.json";
    m.storage.files[path] = fscs::profiles::exportProfileCode(original, false);
    m.storage.failNextWrite = true;
    m.drain();
    m.panel("ImportProfileFile", {{"filename", "test.json"}});
    bool failed = false;
    for (const auto& msg : m.drain())
        if (js::str(msg, "name") == "CommitCompleted") failed = js::str(msg["payload"], "status") == "Failed";
    CHECK(failed);
    CHECK_EQ(m.app.repository().committed().profiles.size(), std::size_t{1});
    CHECK_EQ(m.app.workingProfile(), original);
    m.storage.files[path] = std::string((10u << 20) + 1, 'x');
    auto ack = m.ackFor(m.panel("ImportProfileFile", {{"filename", "test.json"}}));
    CHECK_EQ(js::str(ack, "status"), std::string("Rejected"));
    CHECK(js::str(ack, "reason").find("10 MiB") != std::string::npos);
}

TEST_CASE("module: global tracking settings survive profile changes, save and second panel snapshots") {
    ModuleRig m;m.flight();m.panel("Hello",{{"surface","main"}});m.panel("CreateProfile",{{"name","Tracking globals"},{"forAircraft",true}});
    m.panel("RequestSnapshot");auto settings=m.lastEvent("Snapshot")["payload"]["working"]["settings"];
    CHECK(!settings["host"]["globalHeadTrackingEnabled"].get<bool>());CHECK_EQ(settings["host"]["globalAircraftTracking"],json("both"));
    settings["host"]["globalHeadTrackingEnabled"]=true;settings["host"]["globalAircraftTracking"]="heading";
    m.panel("UpdateDraft",{{"ops",{{{"op","setSettings"},{"settings",settings}}}}},"main-1",m.app.draftRevision());
    m.panel("CommitChanges");CHECK(m.app.repository().committed().settings["host"]["globalHeadTrackingEnabled"].get<bool>());
    CHECK_EQ(m.app.repository().committed().settings["host"]["globalAircraftTracking"],json("heading"));
    m.panel("CreateProfile",{{"name","Another aircraft"},{"forAircraft",false}});
    m.panel("Hello",{{"surface","mini"}},"mini-1");const auto snapshot=m.lastEvent("Snapshot")["payload"];
    CHECK(snapshot["working"]["settings"]["host"]["globalHeadTrackingEnabled"].get<bool>());CHECK_EQ(snapshot["working"]["settings"]["host"]["globalAircraftTracking"],json("heading"));
}

TEST_CASE("module: global airport library works without an aircraft profile") {
    ModuleRig m;m.flight();m.panel("Hello",{{"surface","main"}});CHECK(!m.app.workingProfile().is_object());
    m.app.onEvent(be::AircraftPosition{40,-90,100},m.t);
    m.panel("PreviewAirportSource",{{"facility",airportFixture()}});auto airport=m.lastEvent("AirportPreview")["payload"]["profile"];
    json ids=json::array();for(const auto& cam:airport["cameras"])ids.push_back(cam["id"]);
    m.panel("SaveAirportPreview",{{"icao","KAAA"},{"cameraIds",ids}});
    m.panel("RequestSnapshot");auto snap=m.lastEvent("Snapshot")["payload"];
    CHECK_EQ(snap["airports"]["scope"],json("global"));CHECK_EQ(snap["working"]["profile"]["scope"],json("airport"));
    CHECK(!m.app.workingProfile().is_object());CHECK(m.app.coordinator().profile()!=nullptr);
    auto cam=snap["working"]["profile"]["cameras"][0];cam["name"]="Shared airport camera";cam["positionMetersFRD"][2]=-70;
    auto edit=m.panel("UpdateDraft",{{"ops",{{{"op","setCamera"},{"camera",cam}}}}},"main-1",m.app.draftRevision());CHECK_EQ(js::str(m.ackFor(edit),"status"),std::string("Completed"));
    m.panel("CommitChanges");CHECK(!m.app.dirty());
    CHECK_EQ(m.app.repository().committed().profiles.at(js::str(airport,"profileId")).current["cameras"][0]["name"],json("Shared airport camera"));
    CHECK(!m.app.workingProfile().is_object());
    const auto activate = m.panel("ActivateCamera",{{"cameraId",cam["id"]}});
    CHECK_EQ(js::str(m.ackFor(activate), "status"), std::string("Accepted"));
    m.app.onEvent(be::CameraStatus{SdkAvailability::Acquired,false},m.t);m.frame();
    CHECK_EQ(m.app.coordinator().activeCameraId(),cam["id"].get<std::string>());CHECK(m.camera.submitted.back().referential==Referential::World);
}

TEST_CASE("module: airport drafts follow aircraft profile changes and never enter aircraft copies or exports") {
    ModuleRig m;m.flight();m.panel("Hello",{{"surface","main"}});m.panel("CreateProfile",{{"name","Aircraft A"},{"forAircraft",true}});
    const auto aircraft=m.app.workingProfile();m.app.onEvent(be::AircraftPosition{40,-90,100},m.t);
    m.panel("PreviewAirportSource",{{"facility",airportFixture()}});auto airport=m.lastEvent("AirportPreview")["payload"]["profile"];
    json ids=json::array();for(const auto& cam:airport["cameras"])ids.push_back(cam["id"]);m.panel("SaveAirportPreview",{{"icao","KAAA"},{"cameraIds",ids}});
    m.panel("RequestSnapshot");auto snap=m.lastEvent("Snapshot")["payload"];auto cam=snap["working"]["profile"]["cameras"].back();cam["name"]="Global modified tower";
    m.panel("UpdateDraft",{{"ops",{{{"op","setCamera"},{"camera",cam}}}}},"main-1",m.app.draftRevision());CHECK(m.app.dirty());
    const auto created=m.panel("CreateProfile",{{"name","Aircraft B"},{"from","working"},{"forAircraft",false}});CHECK_EQ(js::str(m.ackFor(created),"status"),std::string("Pending"));
    CHECK_EQ(m.app.workingProfile()["cameras"].size(),aircraft["cameras"].size());
    m.panel("RequestSnapshot");snap=m.lastEvent("Snapshot")["payload"];CHECK_EQ(snap["working"]["profile"]["cameras"].back()["id"],cam["id"]);CHECK_EQ(snap["working"]["profile"]["cameras"].back()["name"],cam["name"]);
    const auto open=m.panel("OpenProfile",{{"profileId",aircraft["profileId"]}});CHECK_EQ(js::str(m.ackFor(open),"status"),std::string("Completed"));
    auto exportRequest=m.panel("ExportProfile",{{"profileId",aircraft["profileId"]},{"working",true}});auto exported=js::parse(js::str(m.ackFor(exportRequest)["result"],"code"));
    CHECK(exported.is_object());CHECK_EQ(exported["profile"]["cameras"].size(),aircraft["cameras"].size());
    m.panel("CommitChanges");CHECK_EQ(m.app.repository().committed().profiles.at(js::str(aircraft,"profileId")).current,aircraft);
    CHECK_EQ(m.app.repository().committed().profiles.at(js::str(airport,"profileId")).current["cameras"].back()["name"],cam["name"]);
    auto bind=m.panel("BindProfileToAircraft",{{"profileId",airport["profileId"]}});CHECK_EQ(js::str(m.ackFor(bind),"status"),std::string("Rejected"));
}

TEST_CASE("module: explicit airport regeneration discards only target edits and failed saves preserve them") {
    ModuleRig m;m.flight();m.panel("Hello",{{"surface","main"}});m.panel("CreateProfile",{{"name","Aircraft"},{"forAircraft",true}});m.app.onEvent(be::AircraftPosition{40,-90,100},m.t);
    for(const auto* code:{"KAAA","KBBB"}) {
        m.panel("PreviewAirportSource",{{"facility",airportFixture(code,std::string(code)=="KAAA"?40:40.1)}});auto preview=m.lastEvent("AirportPreview")["payload"]["profile"];
        json ids=json::array();for(const auto& cam:preview["cameras"])ids.push_back(cam["id"]);m.panel("SaveAirportPreview",{{"icao",code},{"cameraIds",ids}});
        m.panel("SelectAirport",{{"icao",code}});m.panel("RequestSnapshot");auto cam=m.lastEvent("Snapshot")["payload"]["working"]["profile"]["cameras"].back();cam["name"]=std::string(code)+" unsaved edit";
        m.panel("UpdateDraft",{{"ops",{{{"op","setCamera"},{"camera",cam}}}}},"main-1",m.app.draftRevision());
    }
    m.panel("UpdateDraft",{{"ops",{{{"op","setProfileFields"},{"name","Unsaved aircraft title"}}}}},"main-1",m.app.draftRevision());
    m.panel("SelectAirport",{{"icao","KAAA"}});
    m.panel("PreviewAirportSource",{{"facility",airportFixture()},{"options",{{"runways",false},{"parking",false},{"taxi",false},{"tower",true}}}});auto preview=m.lastEvent("AirportPreview")["payload"]["profile"];
    const json request={{"icao","KAAA"},{"cameraIds",{preview["cameras"][0]["id"]}},{"replace",true},{"discardAirportEdits",true}};
    auto guarded=request;guarded.erase("discardAirportEdits");auto refused=m.panel("SaveAirportPreview",guarded);CHECK_EQ(js::str(m.ackFor(refused),"status"),std::string("Rejected"));
    m.storage.failNextWrite=true;m.panel("SaveAirportPreview",request);CHECK_EQ(js::str(m.lastEvent("CommitCompleted")["payload"],"status"),std::string("Failed"));
    m.panel("RequestSnapshot");const auto failedSnapshot=m.lastEvent("Snapshot");CHECK_EQ(failedSnapshot["payload"]["working"]["profile"]["cameras"].back()["name"],json("KAAA unsaved edit"));
    m.panel("SaveAirportPreview",request);CHECK_EQ(js::str(m.lastEvent("CommitCompleted")["payload"],"status"),std::string("Committed"));
    m.panel("RequestSnapshot");auto snap=m.lastEvent("Snapshot")["payload"];CHECK_EQ(snap["working"]["profile"]["cameras"].size(),m.app.workingProfile()["cameras"].size()+1);CHECK_EQ(m.app.workingProfile()["name"],json("Unsaved aircraft title"));
    m.panel("SelectAirport",{{"icao","KBBB"}});m.panel("RequestSnapshot");const auto otherSnapshot=m.lastEvent("Snapshot");CHECK_EQ(otherSnapshot["payload"]["working"]["profile"]["cameras"].back()["name"],json("KBBB unsaved edit"));CHECK(m.app.dirty());
}

TEST_CASE("module: airport preview uses global category heights and vertical edits become overrides") {
 ModuleRig m;m.flight();m.panel("Hello",{{"surface","main"}});
 m.panel("RequestSnapshot");auto settings=m.lastEvent("Snapshot")["payload"]["working"]["settings"];
 settings["host"]["airportCategoryHeights"]={{"runways",8},{"gates",12},{"apron",6},{"taxi",9},{"tower",50}};
 auto set=m.panel("UpdateDraft",{{"ops",{{{"op","setSettings"},{"settings",settings}}}}},"main-1",m.app.draftRevision());
 CHECK_EQ(js::str(m.ackFor(set),"status"),std::string("Completed"));
 m.app.onEvent(be::AircraftPosition{40,-90,100},m.t);
 m.panel("PreviewAirportSource",{{"facility",airportFixture()}});auto airport=m.lastEvent("AirportPreview")["payload"]["profile"];
 CHECK_NEAR(airport["cameras"][0]["positionMetersFRD"][2].get<double>(),-8,1e-6);
 CHECK_NEAR(airport["cameras"].back()["positionMetersFRD"][2].get<double>(),-50,1e-6);
 json ids=json::array();for(const auto& cam:airport["cameras"])ids.push_back(cam["id"]);
 m.panel("SaveAirportPreview",{{"icao","KAAA"},{"cameraIds",ids}});
 m.panel("RequestSnapshot");auto snapshot=m.lastEvent("Snapshot")["payload"];
 auto cam=snapshot["working"]["profile"]["cameras"][0];cam["positionMetersFRD"][2]=-70;
 const auto changed=m.panel("UpdateDraft",{{"ops",{{{"op","setCamera"},{"camera",cam}}}}},"main-1",m.app.draftRevision());
 CHECK_EQ(js::str(m.ackFor(changed),"status"),std::string("Completed"));
 m.panel("RequestSnapshot");snapshot=m.lastEvent("Snapshot")["payload"];
 CHECK_NEAR(snapshot["working"]["profile"]["cameras"][0]["airportOverrides"]["heightMeters"].get<double>(),70,1e-6);
 cam=snapshot["working"]["profile"]["cameras"][0];cam["airportOverrides"].erase("heightMeters");
 m.panel("UpdateDraft",{{"ops",{{{"op","setCamera"},{"camera",cam}}}}},"main-1",m.app.draftRevision());
 m.panel("RequestSnapshot");snapshot=m.lastEvent("Snapshot")["payload"];
 CHECK(!snapshot["working"]["profile"]["cameras"][0]["airportOverrides"].contains("heightMeters"));
}

TEST_CASE("module: controller capture selects the chosen device and completes on release") {
    ModuleRig m; m.flight(); m.panel("Hello",{{"surface","main"}});m.drain();
    CHECK_EQ(js::str(m.ackFor(m.panel("StartControllerCapture",{{"deviceId",2}})),"status"),std::string("Rejected"));
    m.app.onEvent(be::ControllersList{{{2,"Yoke"},{3,"Pedals"}}},m.t);m.drain();
    CHECK_EQ(js::str(m.ackFor(m.panel("StartControllerCapture",{{"deviceId",2},{"captureId","listen-1"}})),"status"),std::string("Accepted"));
    CHECK_EQ(m.services.captureDevice,2); CHECK(!m.services.nativeMouseEnabled);
    const auto shortcut = static_cast<std::size_t>(std::find(m.services.mapped.begin(),m.services.mapped.end(),"VK_LCONTROL+VK_LMENU+M")-m.services.mapped.begin());
    CHECK(shortcut < m.services.mapped.size());
    m.app.onEvent(be::InputEvent{shortcut,true,1,false},m.t);
    CHECK(m.lastEvent("SurfaceRequest").is_null());
    m.app.onEvent(be::ControllerButton{3,4,true,m.services.captureGeneration},m.t);m.app.onEvent(be::ControllerButton{3,4,false,m.services.captureGeneration},m.t);
    m.app.onEvent(be::ControllerButton{2,4,false,m.services.captureGeneration},m.t);CHECK(m.lastEvent("ControllerInputCaptured").is_null());
    m.app.onEvent(be::ControllerButton{2,4,true,m.services.captureGeneration},m.t);CHECK(m.lastEvent("ControllerInputCaptured").is_null());
    m.app.onEvent(be::ControllerButton{2,5,true,m.services.captureGeneration},m.t);m.app.onEvent(be::ControllerButton{2,5,false,m.services.captureGeneration},m.t);
    CHECK(m.lastEvent("ControllerInputCaptured").is_null());
    m.app.onEvent(be::ControllerButton{2,4,false,m.services.captureGeneration},m.t);
    const auto result=m.lastEvent("ControllerInputCaptured");
    CHECK_EQ(js::str(result,"to"),std::string("main-1"));
    CHECK_EQ(js::str(result["payload"],"captureId"),std::string("listen-1"));
    CHECK_EQ(js::str(result["payload"]["input"],"definition"),std::string("joystick:2:button:4"));
    CHECK(fscs::profiles::InputSpec::fromJson(result["payload"]["input"]).has_value());
    CHECK_EQ(m.services.captureDevice,-1);
    m.app.onEvent(be::ControllerButton{2,4,false,m.services.captureGeneration},m.t);CHECK(m.lastEvent("ControllerInputCaptured").is_null());
}

TEST_CASE("module: controller capture cleanup handles cancel timeout and device loss") {
    ModuleRig m; m.flight();m.panel("Hello",{{"surface","main"}});
    const auto start=[&](){m.app.onEvent(be::ControllersList{{{2,"Yoke"}}},m.t);m.panel("StartControllerCapture",{{"deviceId",2}});m.drain();CHECK_EQ(m.services.captureDevice,2);};
    start();m.panel("StopControllerCapture");CHECK_EQ(m.services.captureDevice,-1);
    start();m.t+=21;m.app.update(m.t);CHECK_EQ(m.services.captureDevice,-1);CHECK_EQ(js::str(m.lastEvent("ControllerCaptureStatus")["payload"],"state"),std::string("timeout"));
    start();m.app.onEvent(be::ControllersList{{}},m.t);CHECK_EQ(m.services.captureDevice,-1);CHECK_EQ(js::str(m.lastEvent("ControllerCaptureStatus")["payload"],"state"),std::string("disconnected"));
    start();m.app.onEvent(be::Disconnected{"unplugged"},m.t);CHECK_EQ(m.services.captureDevice,-1);
}

TEST_CASE("module: dual bindings preserve slots on save and reject physical conflicts") {
    ModuleRig m;m.flight();
    json document{{"schemaVersion",2},{"bindings",json::array({
        {{"action","nextCamera"},{"slot","primary"},{"input",{{"kind","key"},{"definition","K"},{"label","K"}}}},
        {{"action","nextCamera"},{"slot","secondary"},{"input",{{"kind","joystick"},{"deviceId",2},{"deviceName","Yoke"},{"definition","joystick:2:button:3"},{"label","Button 4"}}}}
    })}};
    auto request=m.panel("UpdateDraft",{{"ops",json::array({{{"op","setBindings"},{"bindings",document}}})}});
    CHECK_EQ(js::str(m.ackFor(request),"status"),std::string("Completed"));
    m.panel("CommitChanges");m.frame();
    CHECK(m.app.repository().committed().bindings==document);
    auto conflict=document;conflict["bindings"][1]["input"]=conflict["bindings"][0]["input"];
    request=m.panel("UpdateDraft",{{"ops",json::array({{{"op","setBindings"},{"bindings",conflict}}})}});
    CHECK_EQ(js::str(m.ackFor(request),"status"),std::string("Rejected"));
    CHECK(m.app.repository().committed().bindings==document);
}

TEST_CASE("module: hat capture waits for neutral and returns each cardinal direction") {
    const char* directions[] = {"up", "right", "down", "left"};
    for (int direction = 0; direction < 4; ++direction) {
        ModuleRig m; m.flight(); m.panel("Hello",{{"surface","main"}});
        m.app.onEvent(be::ControllersList{{{2,"T.16000M"},{3,"Pedals"}}},m.t);
        m.panel("StartControllerCapture",{{"deviceId",2},{"captureId","hat-listen"}});m.drain();
        const auto generation=m.services.captureGeneration;
        m.app.onEvent(be::ControllerHat{2,0,0xffffffffu,generation},m.t);
        m.app.onEvent(be::ControllerHat{3,0,9000,generation},m.t);
        m.app.onEvent(be::ControllerHat{3,0,0xffffffffu,generation},m.t);
        m.app.onEvent(be::ControllerHat{2,1,9000,generation},m.t);
        m.app.onEvent(be::ControllerHat{2,1,0xffffffffu,generation},m.t);
        CHECK(m.lastEvent("ControllerInputCaptured").is_null());
        m.app.onEvent(be::ControllerHat{2,0,static_cast<std::uint32_t>(direction*9000),generation},m.t);
        CHECK(m.lastEvent("ControllerInputCaptured").is_null());
        // A different direction while held does not replace the first choice.
        m.app.onEvent(be::ControllerHat{2,0,static_cast<std::uint32_t>(((direction+1)%4)*9000),generation},m.t);
        m.app.onEvent(be::ControllerButton{2,4,true,generation},m.t);
        m.app.onEvent(be::ControllerButton{2,4,false,generation},m.t);
        CHECK(m.lastEvent("ControllerInputCaptured").is_null());
        m.app.onEvent(be::ControllerHat{2,0,0xffffffffu,generation},m.t);
        const auto result=m.lastEvent("ControllerInputCaptured");
        CHECK(!result.is_null());if(result.is_null())continue;
        CHECK_EQ(js::str(result,"to"),std::string("main-1"));
        CHECK_EQ(js::str(result["payload"],"captureId"),std::string("hat-listen"));
        const auto input=result["payload"]["input"];
        CHECK_EQ(js::str(input,"definition"),std::string("joystick:2:POV:0"));
        CHECK_EQ(js::str(input,"pov"),std::string(directions[direction]));
        CHECK(fscs::profiles::InputSpec::fromJson(input).has_value());
        CHECK_EQ(m.services.captureDevice,-1);
        m.app.onEvent(be::ControllerHat{2,0,0xffffffffu,generation},m.t);
        CHECK(m.lastEvent("ControllerInputCaptured").is_null());
    }
}

TEST_CASE("module: hat diagonals select one clockwise cardinal") {
    const char* directions[] = {"right", "down", "left", "up"};
    for (int diagonal = 0; diagonal < 4; ++diagonal) {
        ModuleRig m;m.flight();m.panel("Hello",{{"surface","main"}});
        m.app.onEvent(be::ControllersList{{{2,"Yoke"}}},m.t);
        m.panel("StartControllerCapture",{{"deviceId",2}});m.drain();
        const auto generation=m.services.captureGeneration;
        m.app.onEvent(be::ControllerHat{2,0,static_cast<std::uint32_t>(4500+diagonal*9000),generation},m.t);
        m.app.onEvent(be::ControllerHat{2,0,0xffffffffu,generation},m.t);
        const auto result=m.lastEvent("ControllerInputCaptured");
        CHECK(!result.is_null());if(result.is_null())continue;
        CHECK_EQ(js::str(result["payload"]["input"],"pov"),std::string(directions[diagonal]));
    }
}

TEST_CASE("module: capture rejects old generations and a held button locks out hats") {
    ModuleRig m;m.flight();m.panel("Hello",{{"surface","main"}});
    m.app.onEvent(be::ControllersList{{{2,"Yoke"}}},m.t);
    m.panel("StartControllerCapture",{{"deviceId",2},{"captureId","old"}});m.drain();
    const auto oldGeneration=m.services.captureGeneration;
    m.app.onEvent(be::ControllerHat{2,0,9000,oldGeneration},m.t);
    m.panel("StartControllerCapture",{{"deviceId",2},{"captureId","current"}});m.drain();
    const auto generation=m.services.captureGeneration;CHECK(generation!=oldGeneration);
    m.app.onEvent(be::ControllerHat{2,0,0xffffffffu,oldGeneration},m.t);
    m.app.onEvent(be::ControllerHat{2,0,9000,oldGeneration},m.t);
    m.app.onEvent(be::ControllerHat{2,0,0xffffffffu,oldGeneration},m.t);
    m.app.onEvent(be::ControllerButton{2,3,true,oldGeneration},m.t);
    m.app.onEvent(be::ControllerButton{2,3,false,oldGeneration},m.t);
    CHECK(m.lastEvent("ControllerInputCaptured").is_null());
    m.app.onEvent(be::ControllerButton{2,3,true,generation},m.t);
    m.app.onEvent(be::ControllerHat{2,0,9000,generation},m.t);
    m.app.onEvent(be::ControllerHat{2,0,0xffffffffu,generation},m.t);
    CHECK(m.lastEvent("ControllerInputCaptured").is_null());
    m.app.onEvent(be::ControllerButton{2,3,false,generation},m.t);
    const auto result=m.lastEvent("ControllerInputCaptured");
    CHECK(!result.is_null());if(result.is_null())return;
    CHECK_EQ(js::str(result["payload"],"captureId"),std::string("current"));
    CHECK_EQ(js::str(result["payload"]["input"],"definition"),std::string("joystick:2:button:3"));
    CHECK(!result["payload"]["input"].contains("pov"));
}

TEST_CASE("module: cancel timeout and disconnect discard a pending hat") {
    for (int reason=0;reason<3;++reason) {
        ModuleRig m;m.flight();m.panel("Hello",{{"surface","main"}});
        m.app.onEvent(be::ControllersList{{{2,"Yoke"}}},m.t);
        m.panel("StartControllerCapture",{{"deviceId",2}});m.drain();
        const auto generation=m.services.captureGeneration;
        m.app.onEvent(be::ControllerHat{2,0,18000,generation},m.t);
        if(reason==0)m.panel("StopControllerCapture");
        if(reason==1){m.t+=21;m.app.update(m.t);}
        if(reason==2)m.app.onEvent(be::ControllersList{{}},m.t);
        CHECK_EQ(m.services.captureDevice,-1);
        m.app.onEvent(be::ControllerHat{2,0,0xffffffffu,generation},m.t);
        CHECK(m.lastEvent("ControllerInputCaptured").is_null());
    }
}

TEST_CASE("module: capture mapping failures surface errors and ignore stale attempts") {
    ModuleRig m;m.flight();m.panel("Hello",{{"surface","main"}});
    m.app.onEvent(be::ControllersList{{{2,"T.16000M"}}},m.t);
    m.panel("StartControllerCapture",{{"deviceId",2},{"captureId","previous"}});m.drain();
    const auto oldGeneration=m.services.captureGeneration;
    m.panel("StartControllerCapture",{{"deviceId",2},{"captureId","current"}});m.drain();
    const auto generation=m.services.captureGeneration;
    m.app.onEvent(be::ControllerCaptureMappingStatus{2,oldGeneration,false,"","state",1},m.t);
    m.app.onEvent(be::ControllerCaptureMappingStatus{3,generation,false,"","state",1},m.t);
    CHECK_EQ(m.services.captureDevice,2);
    CHECK(m.lastEvent("ControllerCaptureStatus").is_null());
    // One unsupported optional button does not disable the valid buttons or hat.
    m.app.onEvent(be::ControllerCaptureMappingStatus{2,generation,true,"joystick:2:button:31","input",1},m.t);
    CHECK_EQ(m.services.captureDevice,2);
    CHECK(m.lastEvent("ControllerCaptureStatus").is_null());
    m.app.onEvent(be::ControllerHat{2,0,9000,generation},m.t);
    m.app.onEvent(be::ControllerCaptureMappingStatus{2,generation,false,"","enable",1},m.t);
    CHECK_EQ(m.services.captureDevice,-1);
    const auto status=m.lastEvent("ControllerCaptureStatus");
    CHECK_EQ(js::str(status["payload"],"state"),std::string("error"));
    CHECK_EQ(js::str(status["payload"],"captureId"),std::string("current"));
    m.app.onEvent(be::ControllerHat{2,0,0xffffffffu,generation},m.t);
    CHECK(m.lastEvent("ControllerInputCaptured").is_null());
    m.panel("StartControllerCapture",{{"deviceId",2},{"captureId","retry"}});m.drain();
    const auto retryGeneration=m.services.captureGeneration;
    m.app.onEvent(be::ControllerButton{2,0,true,retryGeneration},m.t);
    m.app.onEvent(be::ControllerButton{2,0,false,retryGeneration},m.t);
    CHECK(!m.lastEvent("ControllerInputCaptured").is_null());
}

TEST_CASE("module: binoculars binding with panels closed zooms to the working setting and reports its state") {
    ModuleRig m; m.flight(); m.panel("Hello", {{"surface", "mini"}}, "mini-1");
    m.panel("CreateProfile", {{"name", "Binoculars"}, {"forAircraft", true}}, "mini-1");
    m.panel("QualificationStart", json::object(), "mini-1");
    m.panel("ActivateCamera", {{"cameraId", js::str(m.app.workingProfile(), "defaultCameraId")}}, "mini-1");
    m.app.onEvent(be::CameraStatus{SdkAvailability::Acquired, false}, m.t); m.frame();
    const double cameraFov = m.camera.submitted.back().fovRad;
    auto settings = fscs::profiles::defaultSettingsDocument(); settings["host"]["binocularsFovDeg"] = 20;
    m.panel("UpdateDraft", {{"ops", {{{"op", "setSettings"}, {"settings", settings}}}}}, "mini-1", m.app.draftRevision());
    m.drain();
    const auto zoom = static_cast<std::size_t>(std::find(m.services.mapped.begin(), m.services.mapped.end(), "VK_LCONTROL+VK_LMENU+Z") - m.services.mapped.begin());
    CHECK(zoom < m.services.mapped.size());
    m.app.onEvent(be::InputEvent{zoom, true}, m.t);
    auto event = m.lastEvent("BinocularsChanged");
    CHECK(event["payload"]["active"].get<bool>());
    CHECK_NEAR(event["payload"]["fovDeg"].get<double>(), 20, 1e-12);
    m.frame(30);
    CHECK_NEAR(m.camera.submitted.back().fovRad, 20 * fscs::core::kDegToRad, 1e-9);
    // The Bindings page cannot demonstrate a hold: it explains instead of pressing and releasing at once.
    const auto test = m.ackFor(m.panel("TestBinding", {{"binding", {{"action", "binoculars"}, {"viewId", 0}}}}, "mini-1"));
    CHECK(!test["result"]["dispatched"].get<bool>());
    m.app.onEvent(be::InputEvent{zoom, false}, m.t);
    event = m.lastEvent("BinocularsChanged");
    CHECK(!event["payload"]["active"].get<bool>());
    m.frame(30);
    CHECK_NEAR(m.camera.submitted.back().fovRad, cameraFov, 1e-12);
    // Nothing about the zoom reaches the working profile.
    CHECK_EQ(m.app.workingProfile().dump().find("binoculars"), std::string::npos);
}

TEST_CASE("module: parked streamed instrument and window sweep protects edits and restores without reacquiring") {
    ModuleRig seed;
    auto st=seed.app.repository().committed();
    st.txn=1;
    auto doc=fscs::profiles::makeStarterProfile("Fit","jet","Jet");
    doc["calibration"]["nativePilotOrigin"]=true;
    const auto id=js::str(doc,"profileId");
    json targets=json::array();
    for (int i=0;i<3;++i) {
        auto c=doc["cameras"][0];
        const auto cid=fscs::profiles::newUuid();
        c["id"]=cid;
        c["viewId"]=i+2;
        const bool window=i==1;
        c["name"]=window?"Left cabin":i==0?"Captain PFD & ND":"My edited FMC";
        c["positionMetersFRD"]=window?json{-6.,-1.,.1}:json{.08,0.,0.};
        if (window) c["orientationCameraToAnchorXYZW"]={0.,0.,-std::sqrt(.5),std::sqrt(.5)};
        targets.push_back({{"id",cid},{"name",c["name"]},{"window",window},{"position",c["positionMetersFRD"]},
            {"point",window?json{-6.,-1.2,.1}:json{.75,0.,0.}},{"h",window?-90:0},{"p",0}});
        if (i==2) c["positionMetersFRD"][0]=.25;
        doc["cameras"].push_back(c);
        doc["categories"][0]["cameraIds"].push_back(cid);
    }
    st.profiles[id].current=doc;
    const auto body=js::dump({{"profile",id},{"stream",true},{"left",.5},{"eye",{0.,0.,0.}},{"targets",targets}});
    const std::map<std::string,std::string> files{
        {"\\work\\fscs-store-a.json",fscs::profiles::Repository::serialize(st,{})},
        {"\\work\\fscs-targets-v1-"+id+".json",js::dump({{"body",body},{"crc",js::crc32(body)}})}};
    const auto start=[](ModuleRig& m){
        m.camera.nativePilot=fscs::core::Vec3{};
        m.camera.presetNames={"Pilot","PFD","FixedOnPlane_Porthole1","FMC","Tail"};
        SdkPose body;body.referential=Referential::SimObject;body.x=.5;
        m.camera.presetBody=body;
        m.flight("SimObjects/Airplanes/jet/aircraft.cfg","12.2.282174.999");
    };
    const auto count=[](ModuleRig& m,const char* call){
        return std::count(m.camera.calls.begin(),m.camera.calls.end(),call);
    };
    const auto advance=[&](ModuleRig& m,int frames,bool parked) {
        for(int i=0;i<frames;++i){
            be::MotionTelemetry motion;
            motion.motion.parkingBrake=parked?1:0;
            motion.motion.onGround=1;
            motion.motion.groundSpeed=0;
            m.app.onEvent(motion,m.t);
            const auto state=m.app.coordinator().ownership();
            if(state==Ownership::Acquiring)m.app.onEvent(be::CameraStatus{SdkAvailability::Acquired,false},m.t);
            if(state==Ownership::Releasing)m.app.onEvent(be::CameraStatus{SdkAvailability::NotAcquired,false},m.t);
            SdkPose sample;sample.z=.125;
            if(count(m,"definition:FixedOnPlane_Porthole1")){
                // A streamed porthole several rows from the dimensional
                // estimate. Raw native read order on this MSFS build is PHB.
                sample.x=.80;sample.y=.03;sample.z=-8.62;
                sample.pitchDeg=-3.97;sample.bankDeg=-73.875;sample.headingDeg=13.693;
            }
            m.camera.presetEye=sample;
            m.frame();
        }
    };
    ModuleRig m(files);
    start(m);
    advance(m,180,false);
    const auto beforeSweep=m.app.workingProfile();
    CHECK_EQ(count(m,"acquire"),0);
    advance(m,250,true);
    CHECK_EQ(count(m,"acquire"),1);
    CHECK_EQ(count(m,"definition:PFD"),1);
    CHECK_EQ(count(m,"definition:FixedOnPlane_Porthole1"),1);
    CHECK_EQ(count(m,"definition:FMC"),0);
    CHECK_EQ(count(m,"release"),1);
    CHECK(m.camera.submitted.empty());
    CHECK(m.app.workingProfile()==beforeSweep);
    CHECK(m.storage.files.at("\\work\\fscs-store-a.json")==files.at("\\work\\fscs-store-a.json"));
    // Upgrade a previous-generation file after the pilot edited a calibrated
    // camera. The next sweep may move the window, but must keep the edited
    // PFD's original .045 m correction on top of its new .19 m position.
    auto previous=m.storage.files;
    for (auto& [path,bytes]:previous) if (path.find("fscs-fits-v1-")!=std::string::npos) {
        auto old=js::parse(js::str(js::parse(bytes),"body"));
        CHECK_EQ(js::integer(old,"algorithm",0),2);
        old.erase("algorithm");
        old["native"].erase(targets[1]["id"].get<std::string>());
        const auto text=js::dump(old);
        bytes=js::dump({{"body",text},{"crc",js::crc32(text)}});
    }
    st.profiles[id].current["cameras"][1]["positionMetersFRD"][0]=.19;
    previous["\\work\\fscs-store-a.json"]=fscs::profiles::Repository::serialize(st,{});
    ModuleRig upgraded(previous);
    start(upgraded);
    advance(upgraded,250,true);
    CHECK_EQ(count(upgraded,"definition:PFD"),0);
    CHECK_EQ(count(upgraded,"definition:FixedOnPlane_Porthole1"),1);
    ModuleRig afterUpgrade(upgraded.storage.files);
    start(afterUpgrade);
    advance(afterUpgrade,240,true);
    CHECK_EQ(count(afterUpgrade,"acquire"),0);
    afterUpgrade.panel("ActivateCamera",{{"cameraId",targets[0]["id"]}});
    advance(afterUpgrade,90,true);
    CHECK(!afterUpgrade.camera.submitted.empty());
    CHECK_NEAR(afterUpgrade.camera.submitted.back().z,.235,1e-5);
    CHECK_NEAR(afterUpgrade.app.workingProfile()["cameras"][1]["positionMetersFRD"][0].get<double>(),.19,1e-6);
    ModuleRig reload(m.storage.files);
    start(reload);
    advance(reload,240,true);
    CHECK_EQ(count(reload,"acquire"),0);
    for(int i=0;i<3;++i) {
        reload.panel("ActivateCamera",{{"cameraId",targets[i]["id"]}});
        advance(reload,90,true);
        CHECK(!reload.camera.submitted.empty());
        CHECK_NEAR(reload.camera.submitted.back().z,(i==0?.125:i==1?-8.62:.25),1e-5);
        if (i==1) {
            CHECK_NEAR(reload.camera.submitted.back().headingDeg,-73.875,1e-5);
            CHECK_NEAR(reload.camera.submitted.back().bankDeg,13.693,1e-5);
        }
        reload.drain();
        reload.panel("CaptureView",{{"cameraId",targets[i]["id"]}});
        const auto captured=reload.lastEvent("ViewCaptured");
        CHECK(captured.is_object());
        CHECK_NEAR(captured["payload"]["positionMetersFRD"][0].get<double>(),(i==0?.08:i==1?-6.:.25),1e-5);
    }
    ModuleRig edited(files);
    start(edited);
    advance(edited,100,false);
    edited.panel("Hello",{{"surface","main"}});
    auto cam=edited.app.workingProfile()["cameras"][1];
    cam["positionMetersFRD"][0]=.19;
    edited.panel("UpdateDraft",{{"ops",{{{"op","setCamera"},{"camera",cam}}}}},"main-1",edited.app.draftRevision());
    advance(edited,180,true);
    CHECK_EQ(count(edited,"acquire"),0);
    edited.panel("CommitChanges",{{"backup",true}});
    advance(edited,220,true);
    CHECK_EQ(count(edited,"definition:PFD"),0);
    CHECK_EQ(count(edited,"definition:FixedOnPlane_Porthole1"),1);
    CHECK_NEAR(edited.app.workingProfile()["cameras"][1]["positionMetersFRD"][0].get<double>(),.19,1e-6);
    ModuleRig interrupted(files);
    start(interrupted);
    for(int i=0;i<200 && !count(interrupted,"definition:PFD");++i)advance(interrupted,1,true);
    CHECK(interrupted.app.coordinator().sweeping());
    advance(interrupted,5,false);
    advance(interrupted,200,true);
    CHECK_EQ(count(interrupted,"acquire"),1);
    CHECK_EQ(count(interrupted,"release"),1);
    CHECK_EQ(count(interrupted,"definition:FixedOnPlane_Porthole1"),0);
    for(const auto& [key,value]:interrupted.storage.files) CHECK(key.find("fscs-fits-")==std::string::npos);
}

TEST_CASE("camera reads: MSFS A310 native angles are independent of the write path and X-Plane") {
    SdkPose read;
    const auto ms=qualificationFor(json::object(),"12.2.282174.999");
    const auto xp=qualificationFor(json::object(),"X-Plane 12450");
    for(const auto& [pitch,heading,roll]:std::vector<std::array<double,3>>{
        {8.852,-1.507,0.},{74.434,.262,0.},{72.023,.472,0.},{77.613,1.219,0.},{79.034,-.128,0.},
        {.91,82.056,-1.804},{-3.972,-73.875,13.693},{24.292,-21.073,0.}}){
        read.pitchDeg=pitch;
        read.bankDeg=heading;
        read.headingDeg=roll;
        const auto corrected=fromCameraRead(read,ms);
        const auto submitted=toSdk(corrected,ms.contract,Referential::Eyepoint);
        CHECK_NEAR(submitted.pitchDeg,pitch,1e-6);
        CHECK_NEAR(submitted.headingDeg,heading,1e-6);
        CHECK_NEAR(submitted.bankDeg,roll,1e-6);
        CHECK_NEAR(fromCameraRead(submitted,xp).orientation.toPbh().headingDeg,heading,1e-6);
        CHECK_NEAR(fromSdk(submitted,ms.contract).orientation.toPbh().bankDeg,roll,1e-6);
    }
}

TEST_CASE("module: streamed A310 passenger recording aligns named instruments and port and starboard panes") {
    const char* folder=std::getenv("FSCS_TEST_A310");
    if (!folder) return;
    const auto bytes=[&](const std::string& file) {
        std::ifstream input(std::string(folder)+"/"+file,std::ios::binary);
        CHECK(input.good());
        std::ostringstream buf;buf<<input.rdbuf();return buf.str();
    };
    const auto source=js::parse(bytes("references.json"));
    const auto& poses=js::object(source,"poses");
    auto doc=js::parse(bytes("profile.json"));
    const auto id=js::str(doc,"profileId");
    ModuleRig seed;
    auto st=seed.app.repository().committed();
    st.txn=1;
    st.profiles[id].current=doc;
    st.navigation["airlinerLibrary"]["aliases"]["A310"]={id,4};
    std::map<std::string,std::string> files{
        {"\\work\\fscs-store-a.json",fscs::profiles::Repository::serialize(st,{})},
        {"\\work\\fscs-targets-v1-"+id+".json",bytes("targets.json")}};
    const auto raw=[](const json& a) {
        SdkPose result;
        result.x=a[0].get<double>();result.y=a[1].get<double>();result.z=a[2].get<double>();
        result.pitchDeg=a[3].get<double>();result.bankDeg=a[4].get<double>();result.headingDeg=a[5].get<double>();
        result.fovRad=a[6].get<double>()*fscs::core::kDegToRad;
        return result;
    };
    const auto& before=source.at("before");
    const auto pilot=raw(before.at("pose3"));
    const auto start=[&](ModuleRig& m) {
        m.camera.nativePilot=fscs::core::Vec3{pilot.x,pilot.y,pilot.z};
        m.camera.presetBody=raw(before.at("pose1"));
        m.camera.presetBody->referential=Referential::SimObject;
        for (const auto& [name,data]:poses.items()) m.camera.presetNames.push_back(name);
        m.flight(js::str(before,"aircraft"),"12.2.282174.999");
        m.app.onEvent(be::AircraftTitle{"A310"},m.t);
    };
    ModuleRig m(files);
    start(m);
    std::size_t seen=0;
    for (int i=0;i<1000;++i) {
        be::MotionTelemetry motion;motion.motion.parkingBrake=1;
        m.app.onEvent(motion,m.t);
        if(m.app.coordinator().ownership()==Ownership::Acquiring)m.app.onEvent(be::CameraStatus{SdkAvailability::Acquired,false},m.t);
        if(m.app.coordinator().ownership()==Ownership::Releasing)m.app.onEvent(be::CameraStatus{SdkAvailability::NotAcquired,false},m.t);
        while(seen<m.camera.calls.size()) {
            const auto& cmd=m.camera.calls[seen++];
            if(cmd.starts_with("definition:"))m.camera.presetEye=raw(poses.at(cmd.substr(11)));
        }
        m.frame();
    }
    ModuleRig reload(m.storage.files);
    start(reload);
    reload.frame(50);
    const std::map<std::string,std::string> named{
        {"Captain PFD & ND","MIP CPT"},{"FO PFD & ND","MIP FO"},{"Autopilot FCU","FCU"},
        {"Captain MCDU","MCDU CPT"},{"FO MCDU","MCDU FO"},{"Captain radio","RADIOS CPT"},
        {"FO radio","RADIOS FO"},{"Thrust levers","THR LVR"},{"Engine panel overview","ECAM"},
        {"Captain side panel","EFB"},
        {"Left flaps","FixedOnPlane_Porthole02"},{"Right flaps","FixedOnPlane_Porthole01"}};
    std::size_t checked=0;
    for(const auto& cam:doc.at("cameras")) {
        const auto it=named.find(js::str(cam,"name"));
        if(it==named.end())continue;
        reload.panel("ActivateCamera",{{"cameraId",cam["id"]}});
        if(!checked)reload.app.onEvent(be::CameraStatus{SdkAvailability::Acquired,false},reload.t);
        reload.frame(65);
        CHECK(!reload.camera.submitted.empty());
        const auto& displayed=reload.camera.submitted.back();
        const auto reference=raw(poses.at(it->second));
        CHECK_NEAR(displayed.x,reference.x,.001);
        CHECK_NEAR(displayed.y,reference.y,.001);
        CHECK_NEAR(displayed.z,reference.z,.001);
        CHECK_NEAR(displayed.pitchDeg,reference.pitchDeg,.01);
        CHECK_NEAR(displayed.headingDeg,reference.bankDeg,.01);
        CHECK_NEAR(displayed.bankDeg,reference.headingDeg,.01);
        CHECK_NEAR(displayed.fovRad,cam["projection"]["value"].get<double>(),1e-6);
        ++checked;
    }
    CHECK_EQ(checked,named.size());
    const auto envelope=js::parse(bytes("targets.json"));
    const auto plan=js::parse(js::str(envelope,"airframe"));
    const auto& views=js::object(plan,"views");
    bool saved=false;
    for(const auto& [name,text]:m.storage.files) if(name.find("fscs-fits-")!=std::string::npos) {
        const auto data=js::parse(js::str(js::parse(text),"body"));
        CHECK_EQ(js::object(data,"inferred").size(),std::size_t{10});
        CHECK_EQ(js::object(data,"native").size(),std::size_t{12});
        const auto& planned=js::object(data,"planned");
        CHECK_EQ(planned.size(),std::size_t{24});
        std::string edited;
        for(const auto& cam:doc.at("cameras")) {
            const auto cid=js::str(cam,"id");
            if(!planned.contains(cid))continue;
            CHECK(!named.count(js::str(cam,"name")));
            const auto& v=views.at(cid);
            const auto& d=planned.at(cid).at("d");
            const auto& shift=data.at("shift");
            const auto& base=cam.at("positionMetersFRD");
            const auto h=js::num(v,"h",0);
            if(v.contains("station")){
                const auto side=h>0?1.:-1.;
                const double clearance=5.287/2-side*(base[1].get<double>()+d[1].get<double>()-shift[1].get<double>()-.53);
                CHECK(clearance>.14);
                const double crossing=base[0].get<double>()+d[0].get<double>()-shift[0].get<double>()+
                    side*clearance/std::tan(h*fscs::core::kDegToRad);
                CHECK_NEAR(-crossing,js::num(v,"station",0),.00001);
            }
            if(js::str(cam,"name")=="Captain primary display")edited=cid;
            reload.panel("ActivateCamera",{{"cameraId",cid}});
            reload.frame(65);
            const auto& out=reload.camera.submitted.back();
            const auto angles=fromSdk(out,reload.app.coordinator().qualificationState().contract).orientation.toPbh();
            CHECK_NEAR(angles.headingDeg,h,.01);
            CHECK_NEAR(angles.pitchDeg,js::num(v,"p",0),.01);
            CHECK_NEAR(angles.bankDeg,0.,.01);
        }
        CHECK(!edited.empty());
        // Simulate an existing v2 sweep and an edit saved before installation.
        auto old=data;
        old.erase("planned");
        old.erase("planVersion");
        const auto body=js::dump(old);
        auto prior=m.storage.files;
        prior[name]=js::dump({{"body",body},{"crc",js::crc32(body)}});
        for(auto& cam:doc["cameras"])if(cam["id"]==edited)cam["positionMetersFRD"][0]=.313;
        st.profiles[id].current=doc;
        prior["\\work\\fscs-store-a.json"]=fscs::profiles::Repository::serialize(st,{});
        ModuleRig upgrade(prior);
        start(upgrade);
        upgrade.frame(100);
        const auto migrated=js::parse(js::str(js::parse(upgrade.storage.files.at(name)),"body"));
        CHECK_EQ(js::object(migrated,"planned").size(),std::size_t{23});
        CHECK(!js::object(migrated,"planned").contains(edited));
        CHECK(js::object(migrated,"kept").contains(edited));
        CHECK(js::object(migrated,"native")==js::object(data,"native"));
        for(const auto& cmd:upgrade.camera.calls)CHECK(!cmd.starts_with("definition:"));
        saved=true;
    }
    CHECK(saved);
}
