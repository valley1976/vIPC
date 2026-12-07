// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include "common/scenario.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <thread>
#include <vector>

namespace valley_drive {

struct Ego_sample
{
    double t = 0.0;
    double x = 0.0;
    double y = 0.0;
    double yaw = 0.0;
    double v = 0.0;
    double ax = 0.0;
    double ay = 0.0;
    double yaw_rate = 0.0;
    double steer = 0.0;
    double lux = 12000.0;
    double bump = 0.0;
    double ego_s = 0.0;
    double lead_s = 30.0;
    double lead_v = 0.0;
    double lead_distance = 30.0;
    bool gnss_fix = true;
    bool camera_front_occluded = false;
    bool aeb_active = false;
    std::uint64_t epoch_ns = 0;
    std::uint64_t stamp_ns = 0;
};

class Ego_model
{
public:
    using Event_callback = std::function<void(const Scenario_event&)>;

    Ego_model(Scenario scenario, Event_callback callback);
    ~Ego_model();

    Ego_model(const Ego_model&) = delete;
    Ego_model& operator=(const Ego_model&) = delete;

    void start();
    void stop();

    [[nodiscard]] Ego_sample snapshot() const;
    [[nodiscard]] Origin origin() const;
    [[nodiscard]] double duration() const;
    [[nodiscard]] const Scenario& scenario() const noexcept;

private:
    void run();

    Scenario scenario_;
    Event_callback callback_;

    mutable std::mutex mutex_;
    Ego_sample state_;

    std::atomic<bool> stop_{false};
    std::atomic<bool> ready_{false};
    std::thread thread_;
    std::vector<bool> fired_;
    std::uint64_t epoch_ns_ = 0;
};

}  // namespace valley_drive
