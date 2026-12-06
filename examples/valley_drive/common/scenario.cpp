// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#include "common/scenario.h"

#include "scenario_builtin.h"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <sstream>
#include <stdexcept>

namespace valley_drive {

namespace {

double number_or(const nlohmann::json& object, const char* key, double fallback)
{
    if (!object.contains(key) || !object[key].is_number())
        return fallback;
    return object[key].get<double>();
}

std::array<double, 2> lux_or(const nlohmann::json& object)
{
    if (!object.contains("lux"))
        return {12000.0, 12000.0};
    const auto& lux = object["lux"];
    if (lux.is_number())
        return {lux.get<double>(), lux.get<double>()};
    if (lux.is_array() && lux.size() >= 2)
        return {lux[0].get<double>(), lux[1].get<double>()};
    return {12000.0, 12000.0};
}

}  // namespace

Scenario Scenario::parse_text(const std::string& text, bool& ok)
{
    ok = false;
    Scenario scenario;
    try {
        const auto json = nlohmann::json::parse(text);
        scenario.name = json.value("name", std::string{"谷道通勤"});
        scenario.duration = number_or(json, "duration", 30.0);

        if (json.contains("origin")) {
            const auto& origin = json["origin"];
            scenario.origin.latitude =
                number_or(origin, "latitude", 31.2304);
            scenario.origin.longitude =
                number_or(origin, "longitude", 121.4737);
            scenario.origin.altitude = number_or(origin, "altitude", 4.0);
        }

        if (json.contains("lead_vehicle")) {
            const auto& lead = json["lead_vehicle"];
            scenario.lead.distance0 =
                number_or(lead, "distance0", scenario.lead.distance0);
            scenario.lead.cut_in_t =
                number_or(lead, "cut_in_t", scenario.lead.cut_in_t);
            scenario.lead.cut_in_distance =
                number_or(lead, "cut_in_distance",
                          scenario.lead.cut_in_distance);
            scenario.lead.brake_t =
                number_or(lead, "brake_t", scenario.lead.brake_t);
            scenario.lead.brake_decel =
                number_or(lead, "brake_decel", scenario.lead.brake_decel);
        }

        if (!json.contains("segments") || !json["segments"].is_array())
            return scenario;

        for (const auto& item : json["segments"]) {
            Segment segment;
            segment.t0 = number_or(item, "t0", 0.0);
            segment.t1 = number_or(item, "t1", segment.t0);
            segment.v0 = number_or(item, "v0", 0.0);
            segment.v1 = number_or(item, "v1", segment.v0);
            segment.steer = number_or(item, "steer", 0.0);
            segment.lux = lux_or(item);
            segment.bump = number_or(item, "bump", 0.0);
            if (item.contains("gnss") && item["gnss"].is_boolean())
                segment.gnss = item["gnss"].get<bool>();
            if (segment.t1 <= segment.t0)
                throw std::runtime_error{"scenario: invalid segment"};
            scenario.segments.push_back(segment);
        }
        if (scenario.segments.empty())
            return scenario;

        std::sort(scenario.segments.begin(), scenario.segments.end(),
                  [](const Segment& lhs, const Segment& rhs) {
                      return lhs.t0 < rhs.t0;
                  });

        if (json.contains("events") && json["events"].is_array()) {
            for (const auto& item : json["events"]) {
                Scenario_event event;
                event.name = item.value("name", std::string{});
                event.t = number_or(item, "t", 0.0);
                event.severity = item.value("severity", 3);
                event.duration = number_or(item, "duration", 0.0);
                if (!event.name.empty())
                    scenario.events.push_back(event);
            }
            std::sort(scenario.events.begin(), scenario.events.end(),
                      [](const Scenario_event& lhs,
                         const Scenario_event& rhs) {
                          return lhs.t < rhs.t;
                      });
        }

        scenario.duration =
            std::max(scenario.duration, scenario.segments.back().t1);
        for (const auto& event : scenario.events)
            scenario.duration =
                std::max(scenario.duration, event.t + event.duration);

        ok = true;
    } catch (const std::exception&) {
        ok = false;
    }
    return scenario;
}

Scenario Scenario::load(const std::string& path)
{
    if (!path.empty()) {
        std::ifstream input{path, std::ios::binary};
        if (input) {
            std::ostringstream buffer;
            buffer << input.rdbuf();
            bool ok = false;
            auto scenario = parse_text(buffer.str(), ok);
            if (ok && !scenario.segments.empty())
                return scenario;
            std::fprintf(stderr,
                         "scenario: failed to parse %s, using builtin\n",
                         path.c_str());
        } else {
            std::fprintf(stderr,
                         "scenario: cannot open %s, using builtin\n",
                         path.c_str());
        }
    }

    bool ok = false;
    auto scenario = parse_text(kBuiltinScenario, ok);
    if (!ok || scenario.segments.empty())
        throw std::runtime_error{"scenario: builtin fallback is invalid"};
    return scenario;
}

}  // namespace valley_drive
