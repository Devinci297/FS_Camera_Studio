#pragma once
// First-load alignment is local to an installation. The small file holds the
// native reference only. Drafts, exports and profile revisions never contain it.
#include "backend.hpp"
#include "fscs/profiles/json_util.hpp"
#include "fscs/profiles/repository.hpp"

namespace fscs::host {

class PilotCalibration {
public:
    enum class State { Idle, Loading, Waiting, Saving, Saved, Restored, Temporary };
    State state = State::Idle;
    std::string identity;
    std::optional<core::Vec3> origin;
    bool applied = false;

    static std::optional<core::Vec3> vector(const nlohmann::json& v) {
        if (!v.is_array() || v.size() != 3) return {};
        const core::Vec3 p{js::num(v[0],NAN), js::num(v[1],NAN), js::num(v[2],NAN)};
        return p.finite() && p.length() < 150 ? std::optional<core::Vec3>(p) : std::nullopt;
    }

    // The XP study worker reads the immutable aircraft file. The live acf_pe*
    // variables follow head movement, so a displaced view is not a safe seed.
    static std::optional<core::Vec3> acfBody(const nlohmann::json& geometry) {
        const auto& a = js::object(geometry, "acfProperties");
        const core::Vec3 body{js::num(a,"acf/_pe_xyz/0",NAN) * .3048,
            (js::num(a,"acf/_pe_xyz/1",NAN)-js::num(a,"acf/_cgY",NAN)) * .3048,
            (js::num(a,"acf/_pe_xyz/2",NAN)-js::num(a,"acf/_cgZ",NAN)) * .3048};
        return body.finite() && body.length()<150 ? std::optional<core::Vec3>(body) : std::nullopt;
    }

    // Compatibility with the first installed profiles, which predate the
    // factoryPilotFRD field. Never infer this number from an editable camera.
    static std::optional<core::Vec3> legacyPilot(const nlohmann::json& match) {
        if (js::str(match,"strategy")!="aircraftPath") return {};
        const auto key=js::str(match,"modelKey"), variant=js::str(match,"variantKey");
        if (key=="fnx_32x" && variant.starts_with("presets/fnx/fnx_320_"))
            return core::Vec3{-2.450041,-.045291,-.675325};
        if (key=="inibuilds-a380" && variant.starts_with("presets/inibuilds/a380-800_"))
            return core::Vec3{8.470916,.021189,-5.840405};
        if (key=="a350" && variant.starts_with("presets/inibuilds/a350-900_"))
            return core::Vec3{12.410998,.009189,-.504791};
        if (key=="a350" && variant.starts_with("presets/inibuilds/a350-1000_"))
            return core::Vec3{16.2,.009189,-.504791};
        if (key=="flybywire_a320_neo" && js::str(match,"displayName")=="FlyByWire A320neo")
            return core::Vec3{-2.274,-.045,-.77};
        if (key=="pmdg 777-300er" && variant=="presets/pmdg/pmdg 777-300er/config")
            return core::Vec3{0,-.002,-.067};
        if (key=="fasst300" && variant=="presets/devinci/fasst300_300y/config") return core::Vec3{};
        return {};
    }

    // Key and checksum are both verified. Hashes keep aircraft paths out of
    // filenames. A damaged, missing or mismatched file is measured again.
    void begin(profiles::IStorageDriver& io, std::string key, double now) {
        const auto token=++generation_;
        identity=std::move(key);
        origin.reset();
        applied=false;
        sample_.reset();
        nextSample_=now+.35;
        state=identity.empty()?State::Idle:State::Loading;
        if (state==State::Idle) return;
        file_="\\work\\fscs-pilot-v1-"+std::to_string(js::crc32(identity))+".json";
        io.readFile(file_, [this,token](std::optional<std::string> bytes) {
            if (token!=generation_) return;
            state=State::Waiting;
            if (!bytes || bytes->size()>8192) return;
            const auto doc=js::parse(*bytes);
            const auto& data=js::object(doc,"data");
            if (js::str(data,"key")!=identity || js::integer(doc,"crc",-1)!=js::crc32(js::dump(data))) return;
            origin=vector(js::get(data,"xyz"));
            if (origin) state=State::Restored;
        });
    }

    void observe(profiles::IStorageDriver& io, ICameraBackend& camera, double now) {
        if (now<nextSample_) return;
        nextSample_=now+.15;
        const auto value=camera.nativePilotOrigin();
        if (!value || !value->finite() || std::abs(value->x)>3 || std::abs(value->y)>15 || std::abs(value->z)>60) {
            sample_.reset();
            return;
        }
        if (!sample_ || (*sample_-*value).length()>.012) {
            sample_=value;
            stable_=1;
            return;
        }
        if (++stable_>=3) save(io,*value);
    }
    void pause() { sample_.reset(); }

    // Keep the previous file until a valid replacement measurement is available.
    void measureAgain(double now) {
        nextSample_=now+.35;
        sample_.reset();
        origin.reset();
        applied=false;
        state=State::Waiting;
    }

    void save(profiles::IStorageDriver& io, core::Vec3 value) {
        if (state!=State::Waiting) return;
        origin=value;
        state=State::Saving;
        const nlohmann::json data{{"key",identity},{"xyz",{value.x,value.y,value.z}}};
        const auto bytes=js::dump({{"data",data},{"crc",js::crc32(js::dump(data))}});
        const auto token=generation_;
        io.writeFile(file_,bytes,[this,token,bytes,&io](bool ok,std::string) {
            if (token!=generation_) return;
            if (!ok) { state=State::Temporary; return; }
            io.readFile(file_,[this,token,bytes](std::optional<std::string> readback) {
                if (token==generation_) state=readback && *readback==bytes ? State::Saved : State::Temporary;
            });
        });
    }

private:
    std::uint64_t generation_=0;
    std::string file_;
    std::optional<core::Vec3> sample_;
    double nextSample_=0;
    int stable_=0;
};

} // namespace fscs::host

