#include "offsets.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>

using nlohmann::json;

namespace tlou {
namespace {

const json& Field(const json& j, const char* key) {
    static const json kNull;
    if (j.is_object()) {
        auto it = j.find(key);
        if (it != j.end()) return *it;
    }
    return kNull;
}

uint64_t ToU64(const json& j, uint64_t def = 0) {
    if (j.is_number_unsigned()) return j.get<uint64_t>();
    if (j.is_number_integer()) {
        const int64_t v = j.get<int64_t>();
        return v < 0 ? def : static_cast<uint64_t>(v);
    }
    if (j.is_string()) {
        const std::string s = j.get<std::string>();
        if (!s.empty()) return std::strtoull(s.c_str(), nullptr, 0);  // "0x.." or decimal
    }
    return def;
}

int64_t ToI64(const json& j, int64_t def = 0) {
    if (j.is_number_integer()) return j.get<int64_t>();
    if (j.is_number_float()) return static_cast<int64_t>(j.get<double>());
    if (j.is_string()) {
        const std::string s = j.get<std::string>();
        if (!s.empty()) return std::strtoll(s.c_str(), nullptr, 0);
    }
    return def;
}

double ToDouble(const json& j, double def) { return j.is_number() ? j.get<double>() : def; }

std::string ToStr(const json& j) { return j.is_string() ? j.get<std::string>() : std::string(); }

DataType ToType(const json& j, DataType def) {
    if (!j.is_string()) return def;
    const std::string s = j.get<std::string>();
    if (s == "f32" || s == "float") return DataType::F32;
    if (s == "u8" || s == "byte") return DataType::U8;
    return DataType::I32;
}

PointerChain ToChain(const json& j) {
    PointerChain c;
    if (!j.is_object()) return c;
    c.base = ToU64(Field(j, "base"));
    const json& offs = Field(j, "offsets");
    if (offs.is_array())
        for (const auto& o : offs) c.offsets.push_back(ToU64(o));
    return c;
}

}  // namespace

bool CheatConfig::Configured() const {
    if (kind == "patch")
        return !pattern.empty() && !original.empty() && original.size() == patched.size();
    return target.IsSet();
}

bool ParseBytes(const std::string& text, std::vector<uint8_t>& out) {
    out.clear();
    std::istringstream ss(text);
    std::string tok;
    while (ss >> tok) {
        if (tok.size() != 2) return false;
        char* end = nullptr;
        const unsigned long v = std::strtoul(tok.c_str(), &end, 16);
        if (*end != '\0') return false;
        out.push_back(static_cast<uint8_t>(v));
    }
    return true;
}

bool LoadConfig(const std::string& path, Config& out, std::string& error) {
    std::ifstream f(path);
    if (!f) {
        error = "Cannot open " + path;
        return false;
    }
    try {
        const json root = json::parse(f, nullptr, /*allow_exceptions=*/true,
                                      /*ignore_comments=*/true);
        Config c;
        if (root.contains("process")) c.processName = ToStr(root["process"]);
        if (c.processName.empty()) c.processName = "tlou-i.exe";

        const json& world = Field(root, "world");
        c.upAxis = (ToI64(Field(world, "upAxis"), 2) == 1) ? 1 : 2;
        c.unitScale = static_cast<float>(ToDouble(Field(world, "unitScale"), 1.0));
        if (!(c.unitScale > 0.0f)) c.unitScale = 1.0f;

        const json& cheats = Field(root, "cheats");
        if (cheats.is_object()) {
            for (auto it = cheats.begin(); it != cheats.end(); ++it) {
                if (it.key().empty() || it.key()[0] == '_') continue;
                const json& j = it.value();
                CheatConfig cc;
                cc.kind = ToStr(Field(j, "kind"));
                cc.type = ToType(Field(j, "type"), DataType::I32);
                cc.value = ToDouble(Field(j, "value"), 0.0);
                cc.min = ToDouble(Field(j, "min"), 0.0);
                cc.max = ToDouble(Field(j, "max"), 999.0);
                cc.step = ToDouble(Field(j, "step"), 1.0);
                cc.target = ToChain(Field(j, "target"));
                cc.pattern = ToStr(Field(j, "pattern"));
                cc.patchOffset = ToI64(Field(j, "patchOffset"), 0);
                if (!ParseBytes(ToStr(Field(j, "original")), cc.original) ||
                    !ParseBytes(ToStr(Field(j, "patched")), cc.patched)) {
                    error = "Bad hex bytes in cheat '" + it.key() + "'";
                    return false;
                }
                c.cheats[it.key()] = std::move(cc);
            }
        }

        const json& esp = Field(root, "esp");
        c.esp.entityArray = ToChain(Field(esp, "entityArray"));
        c.esp.entityCount = ToChain(Field(esp, "entityCount"));
        c.esp.viewMatrix = ToChain(Field(esp, "viewMatrix"));
        c.esp.maxEntities = static_cast<uint32_t>(
            std::min<uint64_t>(ToU64(Field(esp, "maxEntities"), 256), 2048));
        c.esp.posOffset = ToU64(Field(esp, "posOffset"));
        c.esp.typeOffset = ToU64(Field(esp, "typeOffset"));
        c.esp.healthOffset = ToU64(Field(esp, "healthOffset"));
        c.esp.typeType = ToType(Field(esp, "typeType"), DataType::I32);
        c.esp.columnMajor = Field(esp, "columnMajor").is_boolean() && Field(esp, "columnMajor").get<bool>();
        c.esp.entityHeight = static_cast<float>(ToDouble(Field(esp, "entityHeight"), 1.8));
        for (const char* key : {"infectedTypes", "humanTypes"}) {
            const json& arr = Field(esp, key);
            auto& dst = (std::string(key) == "infectedTypes") ? c.esp.infectedTypes : c.esp.humanTypes;
            if (arr.is_array())
                for (const auto& v : arr) dst.push_back(ToI64(v));
        }

        const json& pl = Field(root, "player");
        c.player.position = ToChain(Field(pl, "position"));
        c.player.forward = ToChain(Field(pl, "forward"));
        c.player.yaw = ToChain(Field(pl, "yaw"));

        const json& sp = Field(root, "spawn");
        c.spawn.enabled = Field(sp, "enabled").is_boolean() && Field(sp, "enabled").get<bool>();
        c.spawn.functionRva = ToU64(Field(sp, "functionRva"));
        c.spawn.giveSlot = ToChain(Field(sp, "giveSlot"));
        c.spawn.giveType = ToType(Field(sp, "giveType"), DataType::I32);
        c.spawn.defaultDistance = static_cast<float>(ToDouble(Field(sp, "defaultDistance"), 2.0));

        const json& weapons = Field(root, "weapons");
        if (weapons.is_array()) {
            for (const auto& w : weapons) {
                WeaponEntry e;
                e.name = ToStr(Field(w, "name"));
                e.category = ToStr(Field(w, "category"));
                e.id = ToI64(Field(w, "id"), 0);
                if (e.category.empty()) e.category = "Other";
                if (!e.name.empty()) c.weapons.push_back(std::move(e));
            }
        }
        out = std::move(c);
        return true;
    } catch (const std::exception& ex) {
        error = std::string("config.json error: ") + ex.what();
        return false;
    }
}

}  // namespace tlou
