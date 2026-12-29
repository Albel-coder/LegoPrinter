#include "ConfigIO.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <fstream>
#include <map>
#include <string>
#include <vector>

namespace {

    std::string trim(const std::string& s) {
        size_t a = 0, b = s.size();
        while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
        while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
        return s.substr(a, b - a);
    }

    std::string toLower(std::string s) {
        std::transform(s.begin(), s.end(), s.begin(),
            [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return s;
    }

    bool parseBool(const std::string& s, bool& out) {
        const std::string v = toLower(trim(s));
        if (v == "true" || v == "1" || v == "yes")  { out = true;  return true; }
        if (v == "false" || v == "0" || v == "no")  { out = false; return true; }
        return false;
    }

    bool parseInt(const std::string& s, int& out) {
        const std::string v = trim(s);
        if (v.empty()) return false;
        try {
            size_t pos = 0;
            int val = std::stoi(v, &pos);
            if (pos != v.size()) return false;
            out = val;
            return true;
        } catch (...) { return false; }
    }

    bool parseDouble(const std::string& s, double& out) {
        const std::string v = trim(s);
        if (v.empty()) return false;
        try {
            size_t pos = 0;
            double val = std::stod(v, &pos);
            if (pos != v.size()) return false;
            out = val;
            return true;
        } catch (...) { return false; }
    }

    // Принимает "0x..." (hex) или десятичное.
    bool parseUint32(const std::string& s, uint32_t& out) {
        const std::string v = trim(s);
        if (v.empty()) return false;
        try {
            size_t pos = 0;
            unsigned long val;
            if (v.size() >= 2 && v[0] == '0' && (v[1] == 'x' || v[1] == 'X')) {
                val = std::stoul(v, &pos, 16);
            } else {
                val = std::stoul(v, &pos, 10);
            }
            if (pos != v.size()) return false;
            out = static_cast<uint32_t>(val);
            return true;
        } catch (...) { return false; }
    }

    bool parseLogCategories(const std::string& s, uint32_t& out) {
        const std::string v = toLower(trim(s));
        if (v.empty()) return false;
        if (v == "default") { out = LOG_CATEGORY_DEFAULT; return true; }
        if (v == "all")     { out = LOG_CATEGORY_ALL;     return true; }
        if (v == "none")    { out = LOG_CATEGORY_NONE;    return true; }

        uint32_t num = 0;
        if (parseUint32(v, num)) { out = num; return true; }

        out = 0;
        bool any = false;
        size_t start = 0;
        while (start <= v.size()) {
            const size_t comma = v.find(',', start);
            std::string token = (comma == std::string::npos)
                ? v.substr(start) : v.substr(start, comma - start);
            token = trim(token);
            if (!token.empty()) {
                bool found = false;
                for (int i = 0; i < 10; ++i) {
                    if (toLower(CATEGORY_NAMES[i]) == token) {
                        out |= (1u << i);
                        found = true;
                        any = true;
                        break;
                    }
                }
                if (!found) return false;
            }
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
        return any;
    }

    bool parseStringList(const std::string& s, std::vector<std::string>& out) {
        out.clear();
        size_t start = 0;
        while (start <= s.size()) {
            const size_t comma = s.find(',', start);
            std::string token = (comma == std::string::npos)
                ? s.substr(start) : s.substr(start, comma - start);
            token = trim(token);
            if (!token.empty()) out.push_back(token);
            if (comma == std::string::npos) break;
            start = comma + 1;
        }
        return true;
    }

    std::string formatDouble(double v) {
        char buf[64];
        auto res = std::to_chars(buf, buf + sizeof(buf), v);
        if (res.ec == std::errc()) return std::string(buf, res.ptr);
        std::snprintf(buf, sizeof(buf), "%.17g", v);
        return buf;
    }

    std::string formatBool(bool v) { return v ? "true" : "false"; }

    std::string formatUint32Hex(uint32_t v) {
        char buf[32];
        std::snprintf(buf, sizeof(buf), "0x%X", v);
        return buf;
    }

    std::string formatLogCategories(uint32_t v) {
        if (v == LOG_CATEGORY_ALL)     return "all";
        if (v == LOG_CATEGORY_DEFAULT) return "default";
        if (v == LOG_CATEGORY_NONE)    return "none";
        std::string out;
        for (int i = 0; i < 10; ++i) {
            if (v & (1u << i)) {
                if (!out.empty()) out += ", ";
                out += toLower(CATEGORY_NAMES[i]);
            }
        }
        return out.empty() ? "none" : out;
    }

    std::string formatStringList(const std::vector<std::string>& v) {
        std::string out;
        for (size_t i = 0; i < v.size(); ++i) {
            if (i) out += ", ";
            out += v[i];
        }
        return out;
    }

    using ValueMap = std::map<std::string, std::map<std::string, std::string>>;

    bool parseFile(const std::string& path, ValueMap& values) {
        std::ifstream file(path);
        if (!file.is_open()) return false;

        std::string currentSection;
        std::string line;
        bool firstLine = true;

        while (std::getline(file, line)) {
            if (firstLine && line.size() >= 3 &&
                static_cast<unsigned char>(line[0]) == 0xEF &&
                static_cast<unsigned char>(line[1]) == 0xBB &&
                static_cast<unsigned char>(line[2]) == 0xBF) {
                line.erase(0, 3);
            }
            firstLine = false;

            line = trim(line);
            if (line.empty()) continue;
            if (line[0] == '#' || line[0] == ';') continue;

            if (line.front() == '[' && line.back() == ']') {
                currentSection = toLower(trim(line.substr(1, line.size() - 2)));
                continue;
            }
            if (currentSection.empty()) continue;

            const size_t eq = line.find('=');
            if (eq == std::string::npos) continue;

            std::string key   = toLower(trim(line.substr(0, eq)));
            std::string value = trim(line.substr(eq + 1));
            values[currentSection][key] = value;
        }
        return true;
    }

    struct Applier {
        const ValueMap& values;
        bool ok = true;

        const std::string* get(const std::string& s, const std::string& k) const {
            auto sit = values.find(s);
            if (sit == values.end()) return nullptr;
            auto kit = sit->second.find(k);
            if (kit == sit->second.end()) return nullptr;
            return &kit->second;
        }
        void b(const std::string& s, const std::string& k, bool& out) {
            if (auto v = get(s, k)) { if (!parseBool(*v, out)) ok = false; }
        }
        void i(const std::string& s, const std::string& k, int& out) {
            if (auto v = get(s, k)) { if (!parseInt(*v, out)) ok = false; }
        }
        void d(const std::string& s, const std::string& k, double& out) {
            if (auto v = get(s, k)) { if (!parseDouble(*v, out)) ok = false; }
        }
        void u16(const std::string& s, const std::string& k, uint16_t& out) {
            if (auto v = get(s, k)) {
                int tmp;
                if (!parseInt(*v, tmp) || tmp < 0 || tmp > 65535) ok = false;
                else out = static_cast<uint16_t>(tmp);
            }
        }
        void u32(const std::string& s, const std::string& k, uint32_t& out) {
            if (auto v = get(s, k)) { if (!parseUint32(*v, out)) ok = false; }
        }
        void sz(const std::string& s, const std::string& k, size_t& out) {
            if (auto v = get(s, k)) {
                int tmp;
                if (!parseInt(*v, tmp) || tmp < 0) ok = false;
                else out = static_cast<size_t>(tmp);
            }
        }
        void str(const std::string& s, const std::string& k, std::string& out) {
            if (auto v = get(s, k)) out = *v;
        }
        void logCat(const std::string& s, const std::string& k, uint32_t& out) {
            if (auto v = get(s, k)) { if (!parseLogCategories(*v, out)) ok = false; }
        }
        void strList(const std::string& s, const std::string& k, std::vector<std::string>& out) {
            if (auto v = get(s, k)) parseStringList(*v, out);
        }
    };

} // namespace

bool ConfigIO::load(const std::string& path, AppConfig& config) {
    ValueMap values;
    if (!parseFile(path, values)) return false;

    Applier a{ values };

    // [printer]
    a.d("printer", "steps_per_mm_x", config.printer.stepsPerMmX);
    a.d("printer", "steps_per_mm_y", config.printer.stepsPerMmY);
    a.d("printer", "max_feedrate", config.printer.maxFeedrate);
    a.d("printer", "feed_scale", config.printer.feedScale);
    a.d("printer", "default_feedrate", config.printer.defaultFeedrate);
    a.i("printer", "z_up_angle", config.printer.zUpAngle);
    a.i("printer", "z_down_angle", config.printer.zDownAngle);
    a.d("printer", "max_accel", config.printer.maxAccel);
    a.d("printer", "max_velocity_steps", config.printer.maxVelocitySteps);
    a.d("printer", "lateral_accel", config.printer.lateralAccel);
    a.d("printer", "curve_window", config.printer.curveWindow);
    a.d("printer", "simplify_tol_mm", config.printer.simplifyTolMm);
    a.d("printer", "smooth_sec", config.printer.smoothSec);
    a.d("printer", "backlash_x_mm", config.printer.backlashXMm);
    a.d("printer", "backlash_y_mm", config.printer.backlashYMm);
    a.d("printer", "reversal_min_mm", config.printer.reversalMinMm);
    a.d("printer", "corner_clip_mm", config.printer.cornerClipMm);
    a.d("printer", "corner_clip_max_mm", config.printer.cornerClipMaxMm);
    a.d("printer", "corner_round_mm", config.printer.cornerRoundMm);
    a.d("printer", "glide_speed", config.printer.glideSpeed);
    a.d("printer", "takeup_velocity", config.printer.takeupVelocity);
    a.d("printer", "takeup_accel", config.printer.takeupAccel);
    a.d("printer", "min_window_speed", config.printer.minWindowSpeed);
    a.d("printer", "travel_velocity", config.printer.travelVelocity);
    a.d("printer", "travel_accel", config.printer.travelAccel);
    a.d("printer", "approach_mm", config.printer.approachMm);
    a.d("printer", "settle_sec", config.printer.settleSec);
    a.d("printer", "pen_down_sec", config.printer.penDownSec);
    a.d("printer", "pen_up_sec", config.printer.penUpSec);
    a.d("printer", "lead_tau_sec", config.printer.leadTauSec);
    a.d("printer", "takeup_lead_sec", config.printer.takeupLeadSec);
    a.u16("printer", "start_threshold", config.printer.startThreshold);
    a.u16("printer", "sync_tolerance", config.printer.syncTolerance);

    // [logging]
    a.logCat("logging", "categories", config.logging.categories);

    // [driver]
    a.sz("driver", "recent_hubs_limit", config.driver.recentHubsLimit);
    a.strList("driver", "lego_name_hints", config.driver.legoNameHints);

    // [controller]
    a.i("controller", "write_retry_count", config.controller.writeRetryCount);
    a.i("controller", "hub_silence_timeout_ms", config.controller.hubSilenceTimeoutMs);

    // [bootloader]
    a.sz("bootloader", "program_chunk_size", config.bootloader.programChunkSize);
    a.u32("bootloader", "flash_start_address", config.bootloader.flashStartAddress);
    a.i("bootloader", "command_timeout_ms", config.bootloader.commandTimeoutMs);
    a.i("bootloader", "erase_settle_ms", config.bootloader.eraseSettleMs);
    a.i("bootloader", "chunk_delay_ms", config.bootloader.chunkDelayMs);
    a.i("bootloader", "program_settle_ms", config.bootloader.programSettleMs);
    a.i("bootloader", "start_app_settle_ms", config.bootloader.startAppSettleMs);
    a.i("bootloader", "checksum_every_n", config.bootloader.checksumEveryN);

    // [printer_protocol]
    a.i("printer_protocol", "program_timeout_ms", config.printerProtocol.programTimeoutMs);
    a.i("printer_protocol", "meta_settle_ms", config.printerProtocol.metaSettleMs);
    a.i("printer_protocol", "chunk_delay_ms", config.printerProtocol.chunkDelayMs);
    a.i("printer_protocol", "final_meta_settle_ms", config.printerProtocol.finalMetaSettleMs);
    a.i("printer_protocol", "start_settle_ms", config.printerProtocol.startSettleMs);

    return a.ok;
}

bool ConfigIO::save(const std::string& path, const AppConfig& config) {
    std::ofstream file(path, std::ios::out | std::ios::trunc);
    if (!file.is_open()) return false;

    file << "# Auto-generated by ConfigIO::save\n";

    auto section = [&](const char* name) { file << "\n[" << name << "]\n"; };
    auto kv = [&](const char* k, const std::string& v) { file << k << " = " << v << "\n"; };

    section("printer");
    kv("steps_per_mm_x", formatDouble(config.printer.stepsPerMmX));
    kv("steps_per_mm_y", formatDouble(config.printer.stepsPerMmY));
    kv("max_feedrate", formatDouble(config.printer.maxFeedrate));
    kv("feed_scale", formatDouble(config.printer.feedScale));
    kv("default_feedrate", formatDouble(config.printer.defaultFeedrate));
    kv("z_up_angle", std::to_string(config.printer.zUpAngle));
    kv("z_down_angle", std::to_string(config.printer.zDownAngle));
    kv("max_accel", formatDouble(config.printer.maxAccel));
    kv("max_velocity_steps", formatDouble(config.printer.maxVelocitySteps));
    kv("lateral_accel", formatDouble(config.printer.lateralAccel));
    kv("curve_window", formatDouble(config.printer.curveWindow));
    kv("simplify_tol_mm", formatDouble(config.printer.simplifyTolMm));
    kv("smooth_sec", formatDouble(config.printer.smoothSec));
    kv("backlash_x_mm", formatDouble(config.printer.backlashXMm));
    kv("backlash_y_mm", formatDouble(config.printer.backlashYMm));
    kv("reversal_min_mm", formatDouble(config.printer.reversalMinMm));
    kv("corner_clip_mm", formatDouble(config.printer.cornerClipMm));
    kv("corner_clip_max_mm", formatDouble(config.printer.cornerClipMaxMm));
    kv("corner_round_mm", formatDouble(config.printer.cornerRoundMm));
    kv("glide_speed", formatDouble(config.printer.glideSpeed));
    kv("takeup_velocity", formatDouble(config.printer.takeupVelocity));
    kv("takeup_accel", formatDouble(config.printer.takeupAccel));
    kv("min_window_speed", formatDouble(config.printer.minWindowSpeed));
    kv("travel_velocity", formatDouble(config.printer.travelVelocity));
    kv("travel_accel", formatDouble(config.printer.travelAccel));
    kv("approach_mm", formatDouble(config.printer.approachMm));
    kv("settle_sec", formatDouble(config.printer.settleSec));
    kv("pen_down_sec", formatDouble(config.printer.penDownSec));
    kv("pen_up_sec", formatDouble(config.printer.penUpSec));
    kv("lead_tau_sec", formatDouble(config.printer.leadTauSec));
    kv("takeup_lead_sec", formatDouble(config.printer.takeupLeadSec));
    kv("start_threshold", std::to_string(config.printer.startThreshold));
    kv("sync_tolerance", std::to_string(config.printer.syncTolerance));

    section("logging");
    kv("categories", formatLogCategories(config.logging.categories));

    section("driver");
    kv("recent_hubs_limit", std::to_string(config.driver.recentHubsLimit));
    kv("lego_name_hints", formatStringList(config.driver.legoNameHints));

    section("controller");
    kv("write_retry_count", std::to_string(config.controller.writeRetryCount));
    kv("hub_silence_timeout_ms", std::to_string(config.controller.hubSilenceTimeoutMs));

    section("bootloader");
    kv("program_chunk_size", std::to_string(config.bootloader.programChunkSize));
    kv("flash_start_address", formatUint32Hex(config.bootloader.flashStartAddress));
    kv("command_timeout_ms", std::to_string(config.bootloader.commandTimeoutMs));
    kv("erase_settle_ms", std::to_string(config.bootloader.eraseSettleMs));
    kv("chunk_delay_ms", std::to_string(config.bootloader.chunkDelayMs));
    kv("program_settle_ms", std::to_string(config.bootloader.programSettleMs));
    kv("start_app_settle_ms", std::to_string(config.bootloader.startAppSettleMs));
    kv("checksum_every_n", std::to_string(config.bootloader.checksumEveryN));

    section("printer_protocol");
    kv("program_timeout_ms", std::to_string(config.printerProtocol.programTimeoutMs));
    kv("meta_settle_ms", std::to_string(config.printerProtocol.metaSettleMs));
    kv("chunk_delay_ms", std::to_string(config.printerProtocol.chunkDelayMs));
    kv("final_meta_settle_ms", std::to_string(config.printerProtocol.finalMetaSettleMs));
    kv("start_settle_ms", std::to_string(config.printerProtocol.startSettleMs));

    return file.good();
}
