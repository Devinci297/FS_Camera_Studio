#pragma once
#include "coordinator.hpp"
#include "pilot_calibration.hpp"

#include <algorithm>
#include <cctype>
#include <set>
#include <string_view>

namespace fscs::host {

// Target coordinates and temporary corrections are in the unedited profile's
// FRD frame. Authoring changes never participate in the landmark search.
class ViewCalibration {
    struct Target {
        std::string id, name;
        core::Vec3 position, point;
        core::Quat facing;
        bool window=false, measured=false;
    };
    struct Candidate {
        double score=1e6;
        ViewFit fit;
    };
    enum class Phase { None, Loading, Ready, Claim, Select, Read, Done, Stopped };
    Phase phase_=Phase::None;
    std::string key_, file_, status_;
    std::uint64_t generation_=0;
    std::uint32_t version_=0;
    bool stream_=false, xp_=false, placed_=false;
    int attempts_=0;
    core::Vec3 eye_, shift_, pilot_;
    double left_=0, gate_=-1, deadline_=0, next_=0, until_=0;
    std::vector<Target> targets_;
    std::vector<std::string> presets_;
    std::size_t index_=0;
    std::optional<core::CameraPose> first_, previous_;
    std::map<std::string,Candidate> matches_;
    ViewFits fits_, priorFits_;
    // Immutable planning data and a separate snapshot of the offsets actually
    // used. Keep the latter when a user edits on top of a calibrated view.
    ViewFits plan_, appliedPlan_;
    std::map<std::string,double> originalFov_;
    std::uint32_t planVersion_=0;
    bool upgrade_=false;
    std::set<std::string> protected_, inferred_;

    static std::string flat(const std::string& name) {
        std::string out;
        for (unsigned char c:name) if (std::isalnum(c)) out+=static_cast<char>(std::tolower(c));
        return out;
    }
    static bool has(const std::string& name,std::initializer_list<const char*> keys) {
        for (const auto* k:keys) if (name.find(k)!=std::string::npos) return true;
        return false;
    }
    static bool glass(const std::string& n) {
        if (has(n,{"windowheat","windowprobe","windshield","antiice","wiper","deice"})) return false;
        return has(n,{"window","porthole","wing","pax","passenger","cabin","seatview"});
    }
    static bool mainPanel(const std::string& n) {
        return n.starts_with("mip") || n.ends_with("mip") || has(n,{"maininstrumentpanel","mainpanel"});
    }
    static bool candidateName(const std::string& n) {
        if (has(n,{"pilot","landing","chase","quickview","drone","belly","gear","tailcam","checklist",
                   "rudder","aileron","elevator","external","deice","light","runway","walkaround"})) return false;
        if (n.starts_with("fixedonplane") && !glass(n)) return false;
        return mainPanel(n)||glass(n)||has(n,{"instrument","panel","pfd","efis","eicas","mfd","ecam","mdcu","mcdu","fms","fmc","cdu",
            "overhead","ovhd","pedestal","throttle","thrust","mcp","autopilot","fcu","glareshield",
            "tablet","efb","avionics","radio","rmp","keyboard","engine","transponder","console","g1000","thrlvr","ohp"});
    }
    static bool compatible(const Target& t,const std::string& n) {
        if (t.window) return glass(n);
        if (glass(n)) return false;
        const auto& s=t.name;
        if (has(n,{"capt","cpt","left"}) && (s.starts_with("fo")||s.starts_with("right"))) return false;
        if ((n.ends_with("fo")||n.starts_with("fo")||has(n,{"right","firstofficer","copilot"})) &&
            (s.starts_with("captain")||s.starts_with("left")||s=="flightinstruments")) return false;
        if (mainPanel(n)) return has(s,{"pfdnd","flightinstruments"});
        if (has(n,{"cdu","fmc","fms","mdcu"})) return has(s,{"fmc","mcdu","navigation"});
        if (has(n,{"tablet","efb"})) return has(s,{"efb","sidepanel"});
        if (has(n,{"mcp","autopilot","fcu","glareshield"})) return has(s,{"autopilot"});
        if (has(n,{"efis","pfd"})) return has(s,{"pfd","primarydisplay","flightinstruments"});
        if (has(n,{"keyboard"})) return has(s,{"keyboard"});
        if (has(n,{"ecam","eicas","engine"})) return has(s,{"ecam","eicas","engine","systemdisplay","centerpanel"});
        if (has(n,{"ovhd","overhead","ohp"})) return has(s,{"overhead","upperpanel"});
        if (has(n,{"pedestal","console"})) return has(s,{"pedestal","thrust","lowerconsole"});
        if (has(n,{"throttle","thrust","thrlvr"})) return has(s,{"thrust","lowerconsole"});
        if (has(n,{"rmp","radio"})) return has(s,{"radio"});
        return has(n,{"instrument","avionics","panel","mfd","g1000"});
    }
    // Strong native labels can identify an instrument even when the estimated
    // panel depth is wrong. Never extend this tolerance to an arbitrary panel.
    static bool namedInstrument(const std::string& n,const std::string& s) {
        if (mainPanel(n)) return true;
        if (has(n,{"ecam","eicas"})) {
            if (has(n,{"upper","upr"})) return s.ends_with("upper");
            if (has(n,{"lower","lwr"})) return s.ends_with("lower");
            return (n=="ecam" || n=="eicas") && (s.ends_with("overview") || s=="centerpanel");
        }
        if (has(n,{"ovhd","overhead","ohp"})) {
            if (has(n,{"aft","rear"})) return s.starts_with("aft");
            if (has(n,{"fwd","forward"})) return s.starts_with("forward");
            return (n=="overhead"||n=="ovhd"||n=="ohp") && (s.ends_with("overview")||s=="upperpanel");
        }
        if (has(n,{"thrlvr","thrustlever","throttle"})) return s.starts_with("thrust");
        if (has(n,{"pedestal"})) return s.starts_with("aft")==has(n,{"aft","rear"}) && s.find("pedestal")!=std::string::npos;
        if (has(n,{"efb","tablet"})) return s.ends_with("efb");
        if (has(n,{"pfd"})) return s.ends_with("primarydisplay");
        return has(n,{"mcdu","mdcu","fmc","cdu","fms","autopilot","fcu","mcp","rmp","radio","keyboard"});
    }
    static json pack(core::Vec3 v) { return {v.x,v.y,v.z}; }
    static core::Quat aim(core::Vec3 v) {
        return core::Quat::fromPbh({-std::atan2(v.z,std::hypot(v.x,v.y))*core::kRadToDeg,0,
                                    std::atan2(v.y,v.x)*core::kRadToDeg});
    }
    static double angle(core::Quat a,core::Quat b) { return core::angleBetween(a,b)*core::kRadToDeg; }
    static core::Vec3 frd(const SdkPose& raw,const Coordinator& coord) {
        return fromSdk(raw,coord.qualificationState().contract).positionFRD;
    }
    void protectEdits(const Coordinator& coord) {
        const auto* p=coord.profile();
        if (!p) return;
        for (const auto& t:targets_) {
            const auto* camera=p->camera(t.id);
            if (camera && camera->mode==profiles::CameraMode::AircraftCockpit &&
                (!originalFov_.count(t.id) || (std::abs(camera->pose.fovRad-originalFov_.at(t.id))<.00001 &&
                                               flat(camera->name)==t.name)) &&
                (camera->pose.positionFRD-t.position).length()<=.0001 &&
                angle(camera->pose.orientation,t.facing)<=.01) continue;
            protected_.insert(t.id);
            // A pose edited on top of an earlier fit should keep that same
            // correction even if the user requests a fresh measurement.
            if (auto old=priorFits_.find(t.id);old!=priorFits_.end()) matches_[t.id]={0,old->second};
            else matches_.erase(t.id);
        }
    }
    void solve(Coordinator& coord) {
        fits_.clear();
        const auto* profile=coord.profile();
        if (!profile) return;
        for (const auto& t:targets_) {
            const auto* camera=profile->camera(t.id);
            if (!camera || camera->mode!=profiles::CameraMode::AircraftCockpit ||
                (protected_.count(t.id) && !matches_.count(t.id))) continue;
            // Keep the lens inside the measured pane. Instrument cameras follow
            // small seating changes but aim at the original panel surface.
            const auto focus=t.point+shift_;
            const double depth=(t.point-t.position).length();
            auto lens=t.position+shift_;
            if (!t.window && depth>.20) {
                const double move=std::min(.06,shift_.length()*.45);
                if (move>1e-6) lens=lens-shift_*(move/shift_.length());
            }
            auto turn=aim(focus-lens)*t.facing.conjugate();
            if (angle(turn,{})>12) { lens=t.position+shift_;turn={}; }
            ViewFit fit{lens-t.position,turn.normalized()};
            if (auto it=matches_.find(t.id);it!=matches_.end()) fit=it->second.fit;
            if (auto it=appliedPlan_.find(t.id);it!=appliedPlan_.end()) fit=it->second;
            if (fit.apply(camera->pose).withinLimits()) fits_[t.id]=fit;
        }
        coord.setViewFits(fits_);
        placed_=true;
    }
    void readPlan(const json& envelope) {
        const auto body=js::str(envelope,"airframe");
        if (body.empty() || js::integer(envelope,"airframeCrc",-1)!=js::crc32(body)) return;
        const auto data=js::parse(body);
        if (js::integer(data,"baseline",-1)!=version_ || js::integer(data,"schema",0)!=1) return;
        const auto& views=js::object(data,"views");
        for (const auto& t:targets_) {
            if (t.measured || !views.contains(t.id)) continue;
            const auto& item=views.at(t.id);
            const auto d=PilotCalibration::vector(js::get(item,"d"));
            const auto fov=js::num(item,"fov",0);
            const auto q=core::Quat::fromPbh({js::num(item,"p",NAN),0,js::num(item,"h",NAN)});
            if (!d || d->length()>.85 || !q.finite() || angle(q,t.facing)>(t.window?.01:30.) ||
                fov<.1 || fov>2.8) continue;
            originalFov_[t.id]=fov;
            plan_[t.id]={*d,(q*t.facing.conjugate()).normalized()};
        }
        if (!plan_.empty()) planVersion_=js::crc32(body);
    }
    void applyPlan() {
        for (const auto& t:targets_) {
            if (!plan_.count(t.id) || protected_.count(t.id) ||
                (matches_.count(t.id) && !inferred_.count(t.id))) continue;
            auto fit=plan_.at(t.id);
            fit.shift+=shift_;
            if (t.window && inferred_.count(t.id)) {
                // Retain the native same-side sill correction. Sliding the
                // lens inboard also moves the ray along the fuselage.
                const auto dir=t.facing.rotate({1,0,0});
                if (std::abs(dir.y)<.55) continue;
                const auto delta=matches_.at(t.id).fit.shift-shift_;
                fit.shift+=core::Vec3{delta.y*dir.x/dir.y,delta.y,delta.z};
            }
            appliedPlan_[t.id]=fit;
        }
    }
    // An unmeasured cabin can have a different sill height and wall offset
    // from the dimensional plan. Follow the nearest verified pane on that
    // side and deck. Never transplant its longitudinal station or its roll.
    void refineCabin() {
        for (const auto& t:targets_) {
            if (!t.window || t.measured || matches_.count(t.id) || protected_.count(t.id)) continue;
            const Target* nearest=nullptr;
            double distance=30;
            for (const auto& ref:targets_) {
                if (!ref.window || protected_.count(ref.id) || inferred_.count(ref.id) || !matches_.count(ref.id) ||
                    std::abs(t.position.z-ref.position.z)>.45 ||
                    t.facing.rotate({1,0,0}).y*ref.facing.rotate({1,0,0}).y<=0) continue;
                const auto dx=std::abs(t.position.x-ref.position.x);
                if (dx<distance) { distance=dx;nearest=&ref; }
            }
            if (!nearest) continue;
            const auto delta=matches_.at(nearest->id).fit.shift-shift_;
            const double weight=std::clamp(1.-distance/45.,.35,1.);
            // Limit movement towards the exterior in case the reference is
            // nearly touching the glass. Inboard clearance is less critical.
            const double side=t.facing.rotate({1,0,0}).y>0?1.:-1.;
            const core::Vec3 correction{0,side*std::clamp(side*delta.y,-.30,.06),std::clamp(delta.z,-.24,.24)};
            if (correction.length()<.005) continue;
            matches_[t.id]={0,{shift_+correction*weight,{}}};
            inferred_.insert(t.id);
        }
    }
    // A native preset must point at a single plausible target. Unlabelled or
    // ambiguous views do not qualify. Never infer adjacent panes by mirroring.
    void consider(const std::string& title,const core::CameraPose& actual) {
        const auto n=flat(title);
        const bool explicitPane=has(n,{"porthole","window","passenger","pax","cabin","seatview"});
        const auto dir=actual.orientation.rotate({1,0,0});
        const Target* best=nullptr;
        double first=1e6,second=1e6;
        for (const auto& t:targets_) {
            if (!compatible(t,n)) continue;
            const auto d=actual.positionFRD-(t.position+shift_);
            const auto ray=t.point+shift_-actual.positionFRD;
            const double along=core::dot(ray,dir), miss=(ray-dir*along).length();
            const double degrees=angle(t.facing,actual.orientation);
            double score;
            if (t.window) {
                if (dir.y*t.facing.rotate({1,0,0}).y<=0 || std::abs(dir.y)<.55 || degrees>32) continue;
                if (!t.measured && explicitPane) {
                    // The imported station is an estimate. A native porthole
                    // can sit several rows away but must still face outward
                    // from inside the expected cabin on the same deck.
                    const double side=dir.y>0?1.:-1.;
                    if (std::abs(d.x)>3 || std::abs(d.z)>.36 || side*d.y<-.65 || side*d.y>.15 ||
                        side*(actual.positionFRD.y-factoryPilot().y-left_-shift_.y)<.42 ||
                        (has(n,{"left"}) && side>0) || (has(n,{"right"}) && side<0)) continue;
                    score=std::abs(d.x)+std::abs(d.y)*.4+std::abs(d.z)+degrees*.008;
                } else {
                    if (std::abs(d.x)>(t.measured?.14:.6) || std::abs(d.z)>.28 || std::abs(d.y)>.28 ||
                        along<.04 || along>.72 || miss>(t.measured?.08:.50)) continue;
                    score=d.length()+miss*.5+degrees*.005;
                }
            } else if (!t.measured && namedInstrument(n,t.name)) {
                if (d.length()>.72 || degrees>48 || std::abs(d.y)>.53 || std::abs(d.z)>.55) continue;
                score=d.length()*.4+degrees*.005-.55;
            } else {
                if (d.length()>.55 || along<.14 || along>1.55 || degrees>38 || miss>(t.measured?.085:.17)) continue;
                score=miss*2+d.length()*.4+degrees*.004;
            }
            if (score<first) { second=first;first=score;best=&t; }
            else second=std::min(second,score);
        }
        if (!best || second-first<(best->window && explicitPane && !best->measured?.28:.032) || protected_.count(best->id)) return;
        auto& slot=matches_[best->id];
        if (first>=slot.score) return;
        // Retain measured glass alignment. Use the native viewing direction
        // only where it also clears the measured opening.
        const auto center=best->point+shift_;
        auto lens=actual.positionFRD;
        auto facing=actual.orientation;
        if (best->measured) {
            if (best->window) lens=center-dir*(best->point-best->position).length();
            else facing=aim(center-lens);
        }
        slot={first,{lens-best->position,(facing*best->facing.conjugate()).normalized()}};
    }
    void summary(const std::string& prefix) {
        int native=0,measured=0,estimated=0,edited=0,adjusted=0,planned=0;
        for (const auto& t:targets_) {
            if (protected_.count(t.id)) ++edited;
            else if (appliedPlan_.count(t.id)) ++planned;
            else if (inferred_.count(t.id)) ++adjusted;
            else if (matches_.count(t.id)) ++native;
            else if (t.measured) ++measured;
            else ++estimated;
        }
        status_=prefix;
        for (const auto& [num,label]:{std::pair{native," native"}, {measured," geometry"}, {planned," airframe estimates"}, {adjusted," inferred"}, {estimated," estimated"}, {edited," edited views kept"}})
            if (num) status_+=" · "+std::to_string(num)+label;
    }
    void finish(profiles::IStorageDriver& io,Coordinator& coord,double now) {
        coord.stopSweep(now);
        protectEdits(coord);
        refineCabin();
        applyPlan();
        phase_=Phase::Done;
        solve(coord);
        save(io);
    }
    void save(profiles::IStorageDriver& io) {
        json planned=json::object();
        for (const auto& [id,v]:appliedPlan_) {
            const auto& q=v.rotation;
            planned[id]={{"d",pack(v.shift)},{"q",{q.x,q.y,q.z,q.w}}};
        }
        json native=json::object(),inferred=json::object(),kept=json::object();
        for (const auto& [id,v]:matches_) {
            const auto& q=v.fit.rotation;
            auto& group=protected_.count(id)?kept:inferred_.count(id)?inferred:native;
            group[id]={{"d",pack(v.fit.shift)},{"q",{q.x,q.y,q.z,q.w}}};
        }
        const auto body=js::dump({{"key",key_},{"version",version_},{"algorithm",2},{"shift",pack(shift_)},
                                  {"planVersion",planVersion_},{"planned",planned},
                                  {"native",native},{"inferred",inferred},{"kept",kept},{"protected",protected_}});
        const auto bytes=js::dump({{"body",body},{"crc",js::crc32(body)}});
        const auto token=generation_;
        summary("Saving view calibration");
        io.writeFile(file_,bytes,[this,token,bytes,&io](bool ok,std::string) {
            if (token!=generation_) return;
            if (!ok) { summary("View calibration temporary");return; }
            io.readFile(file_,[this,token,bytes](std::optional<std::string> check) {
                if (token==generation_) summary(check && *check==bytes?"Views calibrated":"View calibration temporary");
            });
        });
    }
    static std::string checkedBody(const std::optional<std::string>& bytes) {
        if (!bytes || bytes->size()>128*1024) return {};
        const auto envelope=js::parse(*bytes);
        const auto body=js::str(envelope,"body");
        return js::integer(envelope,"crc",-1)==js::crc32(body)?body:std::string{};
    }
    bool restore(const std::string& body,Coordinator& coord) {
        const auto data=js::parse(body);
        if (js::str(data,"key")!=key_ || js::integer(data,"version",-1)!=version_) return false;
        const auto base=PilotCalibration::vector(js::get(data,"shift"));
        if (!base || base->length()>1.) return false;
        std::map<std::string,Candidate> restored;
        std::set<std::string> inferred;
        ViewFits planned;
        for (const auto* group:{"native","inferred","kept","planned"}) for (const auto& [id,item]:js::object(data,group).items()) {
            const bool isPlan=std::string_view(group)=="planned";
            const auto d=PilotCalibration::vector(js::get(item,"d"));
            const auto& a=js::array(item,"q");
            if (!d || d->length()>3.5 || a.size()!=4 || (restored.count(id) && !(isPlan && inferred.count(id)))) return false;
            core::Quat q{js::num(a[0],NAN),js::num(a[1],NAN),js::num(a[2],NAN),js::num(a[3],NAN)};
            if (!q.finite() || std::abs(q.norm()-1)>.001 || angle(q,{})>60) return false;
            if (isPlan) { planned[id]={*d,q};continue; }
            restored[id]={0,{*d,q}};
            if (std::string_view(group)=="inferred") inferred.insert(id);
        }
        const auto edited=protected_;
        protected_.clear();
        for (const auto& id:js::array(data,"protected")) if (id.is_string()) protected_.insert(id.get<std::string>());
        shift_=*base;
        matches_=std::move(restored);
        inferred_=std::move(inferred);
        appliedPlan_=std::move(planned);
        if (js::integer(data,"algorithm",1)<2) {
            // Keep the visual offset of every edit made on the previous
            // calibration. Unedited cameras get fresh, correctly ordered reads.
            solve(coord);
            priorFits_=std::move(fits_);
            placed_=false;
            protected_=edited;
            matches_.clear();
            appliedPlan_.clear();
            inferred_.clear();
            shift_={};
            protectEdits(coord);
            solve(coord);
            return false;
        }
        phase_=Phase::Done;
        // A reference update does not invalidate a parked sweep. Reconstruct
        // the exact former transform first so edited poses keep that frame.
        upgrade_=planVersion_ && js::integer(data,"planVersion",0)!=planVersion_;
        summary("Using saved views");
        return true;
    }
public:
    const std::string& status() const { return status_; }
    bool running() const { return phase_==Phase::Claim || phase_==Phase::Select || phase_==Phase::Read; }
    void cancel(Coordinator& coord,double now) {
        coord.stopSweep(now);
        if (phase_!=Phase::None && phase_!=Phase::Done) {
            ++generation_;
            phase_=Phase::Stopped;
            summary("Sweep stopped");
        }
    }
    void begin(profiles::IStorageDriver& io, Coordinator& coord, const std::string& key, double now,bool again=false) {
        coord.stopSweep(now);
        coord.setViewFits({});
        const auto token=generation_+1;
        auto prior=again && key_==key ? std::move(fits_) : ViewFits{};
        *this=ViewCalibration{};
        priorFits_=std::move(prior);
        generation_=token;
        const auto* p=coord.profile();
        if (key.empty() || !p || !profiles::isUuid(p->profileId)) return;
        key_=key;
        xp_=coord.simVersion().starts_with("X-Plane");
        phase_=Phase::Loading;
        file_="\\work\\fscs-fits-v1-"+std::to_string(js::crc32(key))+".json";
        const auto id=p->profileId;
        io.readFile("\\work\\fscs-targets-v1-"+id+".json",[this,token,id,again,&io,&coord](std::optional<std::string> raw) {
            if (token!=generation_ || !coord.profile() || coord.profile()->profileId!=id) return;
            phase_=Phase::None;
            const auto body=checkedBody(raw);
            if (body.empty()) return;
            const auto data=js::parse(body);
            const auto eye=PilotCalibration::vector(js::get(data,"eye"));
            if (js::str(data,"profile")!=id || !eye || js::array(data,"targets").size()>128) return;
            eye_=*eye;
            left_=js::num(data,"left",0);
            stream_=js::boolean(data,"stream",false);
            version_=js::crc32(body);
            for (const auto& j:js::array(data,"targets")) {
                const auto cid=js::str(j,"id");
                const auto* c=coord.profile()->camera(cid);
                const auto origin=PilotCalibration::vector(js::get(j,"position")), point=PilotCalibration::vector(js::get(j,"point"));
                if (!c || c->mode!=profiles::CameraMode::AircraftCockpit || !origin || !point ||
                    (*point-*origin).length()<.04 || (*point-*origin).length()>2.) continue;
                const auto q=core::Quat::fromPbh({js::num(j,"p",0),0,js::num(j,"h",0)});
                if (!q.finite() || angle(q,aim(*point-*origin))>.1) continue;
                targets_.push_back({cid,flat(js::str(j,"name")),*origin,*point,q,
                                    js::boolean(j,"window",false),js::boolean(j,"measured",false)});
            }
            if (targets_.empty()) return;
            readPlan(js::parse(*raw));
            protectEdits(coord);
            phase_=Phase::Ready;
            if (again) return;
            phase_=Phase::Loading;
            io.readFile(file_,[this,token,&coord](std::optional<std::string> bytes) {
                if (token!=generation_) return;
                if (!restore(checkedBody(bytes),coord)) phase_=Phase::Ready;
            });
        });
    }


    void tick(profiles::IStorageDriver& io,Coordinator& coord,ICameraBackend& camera,
              const PilotCalibration& pilot,const json& geometry,bool allowed,double now) {
        if (phase_==Phase::None || phase_==Phase::Loading || phase_==Phase::Stopped) return;
        if (!pilot.applied || !pilot.origin || !coord.profile() || pilot.identity!=key_) {
            if (running()) cancel(coord,now);
            return;
        }
        if (phase_==Phase::Done) {
            if (upgrade_ && allowed && coord.ownership()==Ownership::Observing) {
                solve(coord);
                priorFits_=std::move(fits_);
                appliedPlan_.clear();
                protectEdits(coord);
                applyPlan();
                solve(coord);
                upgrade_=false;
                save(io);
                return;
            }
            if (!placed_ && coord.ownership()==Ownership::Observing) solve(coord);
            return;
        }
        if (xp_) {
            const auto& acf=js::object(geometry,"acfProperties");
            const core::Vec3 live{-js::num(acf,"acf/_pe_xyz/2",NAN)*.3048,js::num(acf,"acf/_pe_xyz/0",NAN)*.3048,
                                  -js::num(acf,"acf/_pe_xyz/1",NAN)*.3048};
            if (!live.finite() || !allowed || coord.ownership()!=Ownership::Observing) return;
            if (!stream_ && (eye_-live).length()<1) shift_=eye_-live;
            finish(io,coord,now);
            return;
        }
        if (!allowed || !coord.canSweep(now)) {
            if (running()) cancel(coord,now);
            else { gate_=-1;status_="View calibration waiting for parking brake and Pilot"; }
            return;
        }
        if (phase_==Phase::Ready) {
            if (coord.ownership()!=Ownership::Observing) { gate_=-1;return; }
            if (now<next_) return;
            next_=now+.2;
            const auto pilotNow=camera.nativePilotOrigin();
            if (!pilotNow || (*pilotNow-*pilot.origin).length()>.09) {
                gate_=-1;status_="Choose Pilot in the simulator cockpit camera menu to calibrate views";return;
            }
            if (gate_<0) { gate_=now;status_="Preparing parked view calibration";return; }
            if (now-gate_<1.) return;
            protectEdits(coord);
            if (protected_.size()==targets_.size()) { finish(io,coord,now);return; }
            const auto body=camera.readPreset(Referential::SimObject);
            SdkPose start;
            start.x=pilot.origin->x;start.y=pilot.origin->y;start.z=pilot.origin->z;
            pilot_=frd(start,coord);
            // A missing body frame need not prevent a native eyepoint match.
            shift_={};
            if (body && body->referential==Referential::SimObject) {
                const auto seat=frd(*body,coord);
                if (seat.finite() && seat.length()<=100 && std::abs(seat.y)<=2.) {
                    shift_=stream_ ? core::Vec3{0,-left_-seat.y,0} : eye_+factoryPilot()-seat;
                    if (shift_.length()>(stream_?.35:1.)) shift_={};
                }
            }
            std::set<std::string> seen;
            for (const auto& name:camera.nativePresets()) {
                if (name.empty() || name.size()>255 || !seen.insert(name).second) continue;
                const auto tag=flat(name);
                if (!candidateName(tag)) continue;
                if (std::any_of(targets_.begin(),targets_.end(),[&](const Target& t){
                    return !protected_.count(t.id) && compatible(t,tag);
                })) presets_.push_back(name);
                if (presets_.size()>=48) break;
            }
            if (presets_.empty()) {
                if (++attempts_<3) {next_=now+1.;return;}
                finish(io,coord,now);
                return;
            }
            if (!coord.startSweep(now)) { cancel(coord,now);return; }
            phase_=Phase::Claim;
            deadline_=now+35;
            status_="Acquiring parked calibration views";
            return;
        }
        if (!coord.sweeping() || now>deadline_) { cancel(coord,now);return; }
        if (phase_==Phase::Claim && coord.ownership()==Ownership::Acquiring) return;
        if (coord.ownership()!=Ownership::Active || !coord.activeCameraId().empty()) { cancel(coord,now);return; }
        if (now<next_) return;
        if (phase_==Phase::Claim) phase_=Phase::Select;
        if (phase_==Phase::Select) {
            if (index_>=presets_.size()) { finish(io,coord,now);return; }
            status_="Calibrating native view "+std::to_string(index_+1)+" of "+std::to_string(presets_.size());
            if (!camera.setUsingDefinition(presets_[index_])) { ++index_;return; }
            first_.reset();
            next_=now+.22; until_=now+.65;
            phase_=Phase::Read;
            return;
        }
        const auto read=camera.readPreset(Referential::Eyepoint);
        if (read && read->referential==Referential::Eyepoint) {
            auto pose=fromCameraRead(*read,coord.qualificationState());
            pose.positionFRD=pose.positionFRD-pilot_+factoryPilot();
            const bool pane=glass(flat(presets_[index_]));
            if (pose.withinLimits() && pose.finite() && std::abs(pose.orientation.toPbh().bankDeg)<(pane?16:7)) {
                if (first_ && (pose.positionFRD-first_->positionFRD).length()<.005 && angle(pose.orientation,first_->orientation)<.25) {
                    // A rejected or delayed definition can leave Pilot or the
                    // previous definition visible, even on two stable reads.
                    const auto pbh=pose.orientation.toPbh();
                    const bool unchanged=((pose.positionFRD-factoryPilot()).length()<.002 &&
                        std::abs(pbh.headingDeg)<5 && std::abs(pbh.pitchDeg)<25) ||
                        (previous_ && (pose.positionFRD-previous_->positionFRD).length()<.002 &&
                         angle(pose.orientation,previous_->orientation)<.1);
                    if (!unchanged) {
                        consider(presets_[index_],pose);
                        previous_=pose;
                        phase_=Phase::Select;
                    }
                }
                first_=pose;
            } else first_.reset();
        } else first_.reset();
        if (now>=until_) phase_=Phase::Select;
        if (phase_==Phase::Select) ++index_;
        next_=now+.065;
    }

    void setFactoryPilot(const core::Vec3& reference) { factoryPilot_=reference; }
private:
    core::Vec3 factoryPilot_{};
    core::Vec3 factoryPilot() const { return factoryPilot_; }
};
} // namespace fscs::host

