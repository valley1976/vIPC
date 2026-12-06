// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include <array>
#include <string>
#include <vector>

namespace valley_drive {

struct Origin
{
    double latitude = 0.0;
    double longitude = 0.0;
    double altitude = 0.0;
};

struct Lead_vehicle
{
    double distance0 = 30.0;
    double cut_in_t = 22.8;
    double cut_in_distance = 18.0;
    double brake_t = 23.0;
    double brake_decel = 6.0;
};

struct Segment
{
    double t0 = 0.0;
    double t1 = 0.0;
    double v0 = 0.0;
    double v1 = 0.0;
    double steer = 0.0;
    std::array<double, 2> lux{12000.0, 12000.0};
    double bump = 0.0;
    bool gnss = true;
};

struct Scenario_event
{
    std::string name;
    double t = 0.0;
    int severity = 3;
    double duration = 0.0;
};

struct Scenario
{
    std::string name = "谷道通勤";
    double duration = 30.0;
    Origin origin;
    Lead_vehicle lead;
    std::vector<Segment> segments;
    std::vector<Scenario_event> events;

    // 优先读取 path；缺失、解析失败或 segments 为空时使用构建时嵌入的副本。
    static Scenario load(const std::string& path);
    static Scenario parse_text(const std::string& text, bool& ok);
};

}  // namespace valley_drive
