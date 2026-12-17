#include "fscs/profiles/repository.hpp"

#include "fscs/profiles/bindings.hpp"
#include "fscs/profiles/json_util.hpp"

#include <algorithm>
#include <cctype>
#include <memory>
#include <set>

namespace fscs::profiles {

namespace {

constexpr const char* kFormat = "fs-camera-studio-store";
constexpr int kFormatVersion = 1;
constexpr std::size_t kRecentRequestIds = 64;

std::string hex32(std::uint32_t v) {
    static const char* h = "0123456789abcdef";
    std::string s(8, '0');
    for (int i = 7; i >= 0; --i) {
        s[i] = h[v & 15];
        v >>= 4;
    }
    return s;
}

std::string profileFileKey(const json& doc) {
    std::string key = js::str(js::object(doc, "aircraftMatch"), "modelKey");
    if (js::str(doc, "scope") == "airport") key = "airport-" + js::str(js::object(doc, "airport"), "icao");
    if (key.empty()) key = "unassigned-" + js::str(doc, "profileId");
    return key;
}

}  // namespace

Repository::Repository(IStorageDriver& driver, std::string slotA, std::string slotB) : driver_(driver) {
    slots_[0] = std::move(slotA);
    slots_[1] = std::move(slotB);
    state_.settings = defaultSettingsDocument();
    state_.bindings = defaultBindingsDocument();
}

std::string aircraftProfileFile(const std::string& modelKey) {
    if(modelKey.rfind("airport-",0)==0 && modelKey.size()<=16 && std::all_of(modelKey.begin()+8,modelKey.end(),[](char c){return std::isalnum(static_cast<unsigned char>(c));}))
        return "\\work\\fscs-"+modelKey+".json";
    std::string slug;
    for (unsigned char c : modelKey) {
        if (std::isalnum(c)) slug += static_cast<char>(std::tolower(c));
        else if (!slug.empty() && slug.back() != '-') slug += '-';
        if (slug.size() == 60) break;
    }
    while (!slug.empty() && slug.back() == '-') slug.pop_back();
    if (slug.empty()) slug = "unassigned";
    return "\\work\\fscs-profile-" + slug + "-" + hex32(js::crc32(modelKey)) + ".json";
}

std::map<std::string, std::string> aircraftProfileFiles(const json& envelope) {
    const json& payload = js::object(envelope, "payload");
    const json& preferred = js::object(js::object(payload, "navigation"), "lastByModel");
    std::map<std::string, std::vector<json>> byModel;
    for (const auto& rec : js::array(payload, "profiles")) {
        const json& doc = js::object(rec, "current");
        std::string key = js::str(js::object(doc, "aircraftMatch"), "modelKey");
        if(js::str(doc,"scope")=="airport") key="airport-"+js::str(js::object(doc,"airport"),"icao");
        if (key.empty()) key = "unassigned-" + js::str(doc, "profileId");
        byModel[key].push_back(doc);
    }
    std::map<std::string, std::string> files;
    for (const auto& [key, docs] : byModel) {
        auto chosen = docs.begin();
        const std::string id = js::str(preferred, key.c_str());
        for (auto it = docs.begin(); it != docs.end(); ++it) if (js::str(*it, "profileId") == id) chosen = it;
        json out{{"format", "fs-camera-studio-profile"}, {"version", 2}, {"workingCopy", false},
                 {"profile", *chosen}, {"alternateProfiles", json::array()}, {"storeTransaction", js::get(payload, "txn")}};
        for (auto it = docs.begin(); it != docs.end(); ++it) if (it != chosen) out["alternateProfiles"].push_back(*it);
        files[aircraftProfileFile(key)] = out.dump(2, ' ', false, json::error_handler_t::replace);
    }
    return files;
}

std::string Repository::serialize(const StoreState& s, const std::vector<std::string>& recent) {
    json profiles = json::array();
    for (const auto& [id, rec] : s.profiles) profiles.push_back({{"current", rec.current}, {"backups", rec.backups}});
    json payload{{"txn", s.txn},
                 {"miniFavoritesInitialized", true},
                 {"profiles", profiles},
                 {"settings", s.settings},
                 {"bindings", s.bindings},
                 {"navigation", s.navigation},
                 {"recentRequestIds", recent}};
    const std::string body = js::dump(payload);
    // The checksum covers the exact payload text, so any torn or altered write fails verification.
    return std::string("{\"format\":\"") + kFormat + "\",\"version\":" + std::to_string(kFormatVersion) +
           ",\"crc\":\"" + hex32(js::crc32(body)) + "\",\"payload\":" + body + "}";
}

std::optional<StoreState> Repository::deserialize(const std::string& bytes, std::vector<std::string>* notes,
                                                  std::vector<std::string>* recent) {
    if (bytes.size() > kMaxStoreBytes || !js::validUtf8(bytes)) return std::nullopt;
    // Locate the payload text exactly as written so the checksum is computed over the same bytes.
    const std::string marker = ",\"payload\":";
    const auto at = bytes.find(marker);
    if (at == std::string::npos || bytes.empty() || bytes.back() != '}') return std::nullopt;
    const std::string body = bytes.substr(at + marker.size(), bytes.size() - (at + marker.size()) - 1);
    const json head = js::parse(bytes.substr(0, at) + "}");
    if (head.is_discarded() || js::str(head, "format") != kFormat || js::integer(head, "version", 0) != kFormatVersion) return std::nullopt;
    if (js::str(head, "crc") != hex32(js::crc32(body))) return std::nullopt;
    json payload = js::parse(body);
    if (payload.is_discarded() || !payload.is_object()) return std::nullopt;

    // Live verification on this build found SDK +X moves left. Correct the old measured
    // contract once, and preserve every existing physical view (including backups).
    // Future qualification records use a different id and are never overridden here.
    bool correctLateral = false;
    if (payload.contains("navigation") && payload["navigation"].is_object() &&
        payload["navigation"].contains("qualification") && payload["navigation"]["qualification"].is_object()) {
        auto& qualification = payload["navigation"]["qualification"];
        if (qualification.contains("records") && qualification["records"].is_array()) {
            for (auto& record : qualification["records"]) {
                if (!record.is_object() || !record.contains("contract") || !record["contract"].is_object()) continue;
                auto& contract = record["contract"];
                if (js::str(record, "simVersion") == "12.2.282174.999" &&
                    js::str(contract, "id") == "msfs2024-wasm-measured-12.2.282174.999" &&
                    js::get(contract, "axisIndex") == json::array({2,0,1}) &&
                    js::get(contract, "axisSign") == json::array({1,1,-1})) {
                    contract["axisSign"][1] = -1;
                    contract["id"] = "msfs2024-wasm-measured-12.2.282174.999-right-positive-v2";
                    correctLateral = true;
                }
            }
        }
    }
    if (correctLateral && payload.contains("profiles") && payload["profiles"].is_array()) {
        const auto preservePose = [](json& profile) {
            if (!profile.is_object() || !profile.contains("cameras") || !profile["cameras"].is_array()) return;
            for (auto& camera : profile["cameras"]) {
                if (!camera.is_object() || !camera.contains("positionMetersFRD")) continue;
                const auto mode = js::str(camera, "mode");
                if (mode != "aircraftCockpit" && mode != "aircraftExterior") continue;
                auto& position = camera["positionMetersFRD"];
                if (position.is_array() && position.size() == 3 && position[1].is_number()) position[1] = -position[1].get<double>();
            }
        };
        for (auto& record : payload["profiles"]) {
            if (!record.is_object()) continue;
            if (record.contains("current")) preservePose(record["current"]);
            if (record.contains("backups") && record["backups"].is_array())
                for (auto& backup : record["backups"]) preservePose(backup);
        }
    }

    StoreState s;
    s.txn = js::integer(payload, "txn", -1);
    if (s.txn < 1) return std::nullopt;
    for (const auto& rec : js::array(payload, "profiles")) {
        json current = js::get(rec, "current");
        auto v = validateProfile(current);
        if (!v.ok()) {
            if (notes) notes->push_back("A saved profile could not be read and was skipped: " + v.summary());
            continue;
        }
        ProfileRecord r;
        // Older mini panels displayed every camera irrespective of its star. Keep
        // those existing libraries visible once when switching to starred-only.
        // Store-level marking preserves explicit choices in subsequent imports,
        // restored backups and saves, without rewriting historic backups.
        if (!js::boolean(payload, "miniFavoritesInitialized", false))
            for (auto& camera : current["cameras"]) camera["favorite"] = true;
        r.current = std::move(current);
        for (const auto& b : js::array(rec, "backups")) {
            json copy = b;
            if (validateProfile(copy).ok() && r.backups.size() < kBackupsPerProfile) r.backups.push_back(std::move(copy));
        }
        s.profiles[js::str(r.current, "profileId")] = std::move(r);
    }
    s.settings = normalizeSettings(js::get(payload, "settings"));
    const json& bindings = js::get(payload, "bindings");
    s.bindings = parseBindings(bindings).problems.empty() ? upgradeMovementBindings(bindings) : defaultBindingsDocument();
    if (!parseBindings(bindings).problems.empty() && notes) notes->push_back("Saved bindings were damaged; defaults were restored.");
    s.navigation = js::object(payload, "navigation");
    if (recent)
        for (const auto& id : js::array(payload, "recentRequestIds"))
            if (id.is_string()) recent->push_back(id.get<std::string>());
    return s;
}

void Repository::load(LoadDone done) {
    struct Ctx {
        std::optional<std::string> data[2];
        int pending = 2;
    };
    auto ctx = std::make_shared<Ctx>();
    auto finishLoad = [this, ctx, done]() {
        std::vector<std::string> notes;
        std::optional<StoreState> best;
        std::vector<std::string> bestRecent;
        int bestSlot = -1;
        bool anyFile = false;
        for (int i = 0; i < 2; ++i) {
            if (!ctx->data[i]) continue;
            anyFile = true;
            std::vector<std::string> slotNotes, recent;
            auto s = deserialize(*ctx->data[i], &slotNotes, &recent);
            if (!s) continue;
            if (!best || s->txn > best->txn) {
                best = std::move(s);
                bestRecent = std::move(recent);
                bestSlot = i;
                notes = std::move(slotNotes);
            }
        }
        if (best) {
            state_ = std::move(*best);
            recentRequestIds_ = std::move(bestRecent);
            currentSlot_ = bestSlot;
            const int other = 1 - bestSlot;
            if (ctx->data[other] && !deserialize(*ctx->data[other], nullptr, nullptr))
                notes.push_back("An interrupted save was found and ignored; the last complete save was opened.");
        } else if (anyFile) {
            notes.push_back("Saved Camera Studio data could not be read. Starting with an empty library; the damaged files are kept until the next save.");
        }
        auto ready=[this,done,notes=std::move(notes)](std::optional<std::string> bytes) mutable {
            // Hydrate in memory only. The next ordinary save records the
            // library marker, so deleted and edited profiles stay that way.
            if (bytes && bytes->size()<kMaxStoreBytes/2) {
                auto bundle=js::parse(*bytes);
                auto library=js::object(bundle,"library");
                if (!library.empty() && js::array(bundle,"profiles").size()<=300 &&
                    serialize(state_,{}).size()+bytes->size()+262144<kMaxStoreBytes) {
                    std::set<std::string> existing;
                    for (const auto& [_,rec]:state_.profiles) {
                        const auto key=js::str(js::object(rec.current,"aircraftMatch"),"modelKey");
                        if (!key.empty()) existing.insert(key);
                    }
                    for (auto& doc:bundle["profiles"]) {
                        const auto id=js::str(doc,"profileId");
                        const auto key=js::str(js::object(doc,"aircraftMatch"),"modelKey");
                        if (state_.profiles.count(id) || existing.count(key) || !validateProfile(doc).ok()) continue;
                        doc["revision"]=1;
                        state_.profiles.emplace(id,ProfileRecord{std::move(doc),{}});
                    }
                    state_.navigation["airlinerLibrary"]=std::move(library);
                }
            }
            loaded_ = true;
            done(std::move(notes));
            startNext();
        };
        if ((best || !anyFile) && !state_.navigation.contains("airlinerLibrary") && slots_[0]=="\\work\\fscs-store-a.json")
            driver_.readFile("\\work\\fscs-factory-v1.json",std::move(ready));
        else ready(std::nullopt);
    };
    for (int i = 0; i < 2; ++i)
        driver_.readFile(slots_[i], [ctx, i, finishLoad](std::optional<std::string> bytes) {
            ctx->data[i] = std::move(bytes);
            if (--ctx->pending == 0) finishLoad();
        });
}

void Repository::commit(CommitRequest req, CommitDone done) {
    queue_.push_back({std::move(req), std::move(done)});
    if (loaded_) startNext();
}

void Repository::startNext() {
    if (active_ || queue_.empty() || !loaded_) return;
    active_ = true;
    Pending& p = queue_.front();
    const CommitRequest& req = p.req;

    if (!req.requestId.empty() &&
        std::find(recentRequestIds_.begin(), recentRequestIds_.end(), req.requestId) != recentRequestIds_.end()) {
        finish({CommitStatus::Committed, "Already saved.", state_.txn, true});
        return;
    }

    const auto rememberRequest = [this, &req] {
        if (!req.requestId.empty()) {
            recentRequestIds_.push_back(req.requestId);
            if (recentRequestIds_.size() > kRecentRequestIds) recentRequestIds_.erase(recentRequestIds_.begin());
        }
    };
    // Ctrl+S without edits must not copy, serialize, or flush a multi-airport library.
    if (req.upsertProfiles.empty() && req.removeProfiles.empty() &&
        (!req.settings || *req.settings == state_.settings) &&
        (!req.bindings || *req.bindings == state_.bindings) &&
        (!req.navigation || *req.navigation == state_.navigation)) {
        rememberRequest();
        finish({CommitStatus::Committed, "Already saved.", state_.txn});
        return;
    }
    std::set<std::string> exportKeys;
    bool profilesChanged = false;
    StoreState next = state_;
    next.txn = state_.txn + 1;
    for (json doc : req.upsertProfiles) {
        auto v = validateProfile(doc);
        if (!v.ok()) {
            finish({CommitStatus::Failed, "The profile was not saved because it has problems: " + v.summary(), state_.txn});
            return;
        }
        const std::string id = js::str(doc, "profileId");
        auto it = next.profiles.find(id);
        if (it != next.profiles.end()) {
            doc["revision"] = js::integer(it->second.current, "revision", 0);
            if (doc == it->second.current) continue;
            exportKeys.insert(profileFileKey(it->second.current));
            exportKeys.insert(profileFileKey(doc));
            profilesChanged = true;
            doc["revision"] = js::integer(it->second.current, "revision", 0) + 1;
            if (req.backup) {
                it->second.backups.insert(it->second.backups.begin(), it->second.current);
                if (it->second.backups.size() > kBackupsPerProfile) it->second.backups.resize(kBackupsPerProfile);
            }
            it->second.current = std::move(doc);
        } else {
            exportKeys.insert(profileFileKey(doc));
            profilesChanged = true;
            doc["revision"] = 1;
            next.profiles[id] = ProfileRecord{std::move(doc), {}};
        }
    }
    for (const auto& id : req.removeProfiles) {
        const auto found = next.profiles.find(id);
        if (found != next.profiles.end()) { exportKeys.insert(profileFileKey(found->second.current)); profilesChanged = true; next.profiles.erase(found); }
    }
    if (req.settings) next.settings = normalizeSettings(*req.settings);
    if (req.bindings) {
        auto parsed = parseBindings(*req.bindings);
        if (!parsed.problems.empty()) {
            finish({CommitStatus::Failed, "Bindings were not saved: " + parsed.problems.front(), state_.txn});
            return;
        }
        next.bindings = *req.bindings;
    }
    if (req.navigation) next.navigation = *req.navigation;
    if (!profilesChanged && next.settings == state_.settings && next.bindings == state_.bindings && next.navigation == state_.navigation) {
        rememberRequest();
        finish({CommitStatus::Committed, "Already saved.", state_.txn});
        return;
    }
    const auto& beforePreferred = js::object(state_.navigation, "lastByModel");
    const auto& afterPreferred = js::object(next.navigation, "lastByModel");
    for (const auto& [key, value] : beforePreferred.items()) if (js::get(afterPreferred, key.c_str()) != value) exportKeys.insert(key);
    for (const auto& [key, value] : afterPreferred.items()) if (js::get(beforePreferred, key.c_str()) != value) exportKeys.insert(key);

    std::vector<std::string> recent = recentRequestIds_;
    if (!req.requestId.empty()) {
        recent.push_back(req.requestId);
        if (recent.size() > kRecentRequestIds) recent.erase(recent.begin());
    }
    std::string bytes = serialize(next, recent);
    if (bytes.size() > kMaxStoreBytes) {
        finish({CommitStatus::Failed, "Camera Studio's library is full (more than 24 MiB). Delete unused profiles and try again.", state_.txn});
        return;
    }
    json exportProfiles = json::array();
    for (const auto& [id, record] : next.profiles)
        if (exportKeys.count(profileFileKey(record.current))) exportProfiles.push_back({{"current", record.current}});
    driver_.prepareProfileExports(aircraftProfileFiles({{"payload", {{"txn", next.txn}, {"navigation", next.navigation}, {"profiles", std::move(exportProfiles)}}}}));
    const int target = currentSlot_ == 0 ? 1 : 0;  // never overwrite the last valid save
    auto shared = std::make_shared<StoreState>(std::move(next));
    auto expected = std::make_shared<std::string>(bytes);
    driver_.writeFile(slots_[target], std::move(bytes), [this, target, shared, expected, recent](bool ok, std::string err) {
        if (!ok) {
            finish({CommitStatus::Failed, "Your changes were not saved. " + (err.empty() ? std::string("The write failed.") : err), state_.txn});
            return;
        }
        driver_.readFile(slots_[target], [this, target, shared, expected, recent](std::optional<std::string> back) {
            // The candidate was validated before serialization. Exact byte readback already
            // verifies its checksum and content; reparsing every profile and backup is redundant.
            if (!back || *back != *expected) {
                finish({CommitStatus::Failed, "Your changes were not saved: the save could not be verified.", state_.txn});
                return;
            }
            state_ = std::move(*shared);
            recentRequestIds_ = recent;
            currentSlot_ = target;
            finish({CommitStatus::Committed, "Saved.", state_.txn});
        });
    });
}

void Repository::finish(CommitResult r) {
    Pending p = std::move(queue_.front());
    queue_.pop_front();
    active_ = false;
    if (p.done) p.done(r);
    startNext();
}

std::string exportProfileCode(const json& profile, bool workingCopy) {
    json envelope{{"format", "fs-camera-studio-profile"}, {"version", 2}, {"workingCopy", workingCopy}, {"profile", profile}};
    return envelope.dump(2, ' ', false, json::error_handler_t::replace);
}

bool validProfileImportFilename(const std::string& name) {
    if (name.size() < 6 || name.size() > 240 || name.front() == '.' || name.back() == ' ') return false;
    for (const unsigned char ch : name)
        if (ch < 32 || ch == 127 || ch == '/' || ch == '\\' || ch == ':' || ch == '*' || ch == '?' || ch == '"' || ch == '<' || ch == '>' || ch == '|') return false;
    auto suffix = name.substr(name.size() - 5);
    for (char& ch : suffix) if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    return suffix == ".json";
}

std::optional<ImportReport> importProfileCode(const std::string& code, std::string* error) {
    auto fail = [&](const std::string& why) -> std::optional<ImportReport> {
        if (error) *error = why;
        return std::nullopt;
    };
    if (code.size() > kMaxProfileBytes) return fail("The profile code is larger than 10 MiB.");
    if (!js::validUtf8(code)) return fail("The profile code is not valid text.");
    json doc = js::parse(code);
    if (doc.is_discarded()) return fail("This is not a Camera Studio profile code (it is not valid JSON).");
    json profile = doc;
    if (js::str(doc, "format") == "fs-camera-studio-profile") profile = js::get(doc, "profile");
    if (!profile.is_object()) return fail("This is not a Camera Studio profile code.");
    auto v = validateProfile(profile);
    if (!v.ok()) return fail("This profile cannot be imported: " + v.summary());
    ImportReport report;
    reassignIds(profile);  // a copy: never collides with or overwrites an existing profile
    report.cameraCount = js::array(profile, "cameras").size();
    for (const auto& cam : js::array(profile, "cameras")) {
        auto mode = parseMode(js::str(cam, "mode"));
        if (!mode || !modeActivatable(*mode)) report.unsupportedCount++;
    }
    if (report.unsupportedCount)
        report.notes.push_back(std::to_string(report.unsupportedCount) +
                               " camera(s) use view types this version cannot show; they stay visible but cannot be activated.");
    if (js::str(js::object(profile, "calibration"), "adapterContract") != "pending-qualification")
        report.notes.push_back("Its calibration was recorded on another setup; check the views before relying on them.");
    if (v.readOnly) report.notes.push_back("It needs a newer version of Camera Studio and opens read-only.");
    if (v.migrated) report.notes.push_back("It was made with an older version and has been upgraded.");
    report.profile = std::move(profile);
    return report;
}

std::optional<ImportReport> importXCamera(const xcamera::Source& source, std::string* error) {
    auto converted = xcamera::convert(source, error);
    if (!converted) return std::nullopt;
    auto v = validateProfile(converted->profile);
    if (!v.ok()) {
        if (error) *error = "This X-Camera file could not be converted: " + v.summary();
        return std::nullopt;
    }
    ImportReport report;
    report.cameraCount = js::array(converted->profile, "cameras").size();
    report.notes = std::move(converted->notes);
    report.profile = std::move(converted->profile);
    return report;
}

}  // namespace fscs::profiles
