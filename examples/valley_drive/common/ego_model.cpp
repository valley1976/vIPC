// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#include "common/ego_model.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <utility>

namespace valley_drive {

namespace {

constexpr double kWheel_base = 2.7;
constexpr double kPi = 3.14159265358979323846;

std::uint64_t now_ns()
{
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());
}

double smoothstep(double t)
{
    t = std::clamp(t, 0.0, 1.0);
    return t * t * (3.0 - 2.0 * t);
}

}  // namespace

Ego_model::Ego_model(Scenario scenario, Event_callback callback)
    : scenario_{std::move(scenario)}
    , callback_{std::move(callback)}
    , fired_(scenario_.events.size(), false)
{
    const auto& first = scenario_.segments.front();
    state_.t = 0.0;
    state_.v = first.v0;
    state_.steer = first.steer;
    state_.lux = first.lux[0];
    state_.bump = first.bump;
    state_.gnss_fix = first.gnss;
    state_.lead_s = scenario_.lead.distance0;
    state_.lead_v = first.v0;
    state_.lead_distance = scenario_.lead.distance0;
    state_.stamp_ns = now_ns();
}

Ego_model::~Ego_model()
{
    stop();
}

void Ego_model::start()
{
    if (thread_.joinable())
        return;
    epoch_ns_ = now_ns();
    stop_.store(false, std::memory_order_release);
    thread_ = std::thread{[this] { run(); }};
    while (!ready_.load(std::memory_order_acquire))
        std::this_thread::sleep_for(std::chrono::milliseconds{1});
}

void Ego_model::stop()
{
    stop_.store(true, std::memory_order_release);
    if (thread_.joinable())
        thread_.join();
}

Ego_sample Ego_model::snapshot() const
{
    const std::lock_guard<std::mutex> lock{mutex_};
    return state_;
}

Origin Ego_model::origin() const
{
    return scenario_.origin;
}

double Ego_model::duration() const
{
    return scenario_.duration;
}

const Scenario& Ego_model::scenario() const noexcept
{
    return scenario_;
}

void Ego_model::run()
{
    constexpr double dt = 0.005;  // 200 Hz
    const auto start = std::chrono::steady_clock::now();
    std::size_t step = 0;
    bool cut_applied = false;
    bool brake_applied = false;
    bool aeb_started = false;
    bool aeb_finished = false;
    double lead_s = scenario_.lead.distance0;
    double lead_v = scenario_.segments.front().v0;
    double x = 0.0;
    double y = 0.0;
    double yaw = 0.0;
    double ego_s = 0.0;

    while (!stop_.load(std::memory_order_acquire)) {
        const double t = static_cast<double>(step) * dt;
        if (t > scenario_.duration)
            break;

        const auto segment_it = std::find_if(
            scenario_.segments.begin(), scenario_.segments.end(),
            [t](const Segment& segment) {
                return t >= segment.t0 && t <= segment.t1;
            });
        const Segment* segment =
            segment_it != scenario_.segments.end()
                ? &*segment_it
                : &scenario_.segments.back();

        const double span = std::max(1e-9, segment->t1 - segment->t0);
        const double progress =
            std::clamp((t - segment->t0) / span, 0.0, 1.0);
        // 速度按 spec 线性插值；只有光照使用 smoothstep。
        const double v = segment->v0 + (segment->v1 - segment->v0) * progress;
        const double steer = segment->steer;
        const double lux_phase = smoothstep(progress);
        const double lux =
            segment->lux[0] +
            (segment->lux[1] - segment->lux[0]) * lux_phase;
        const double bump = segment->bump;
        const double ax =
            (segment->v1 - segment->v0) / span;  // 线性段的设计加速度
        const double yaw_rate = v * std::tan(steer) / kWheel_base;
        const double ay = v * yaw_rate;

        yaw += yaw_rate * dt;
        x += v * std::cos(yaw) * dt;
        y += v * std::sin(yaw) * dt;
        ego_s += v * dt;

        if (!cut_applied && t >= scenario_.lead.cut_in_t) {
            cut_applied = true;
            lead_s = ego_s + scenario_.lead.cut_in_distance;
            lead_v = v;
        }
        if (!cut_applied) {
            lead_s = ego_s + scenario_.lead.distance0;
            lead_v = v;
        } else {
            if (!brake_applied && t >= scenario_.lead.brake_t)
                brake_applied = true;
            if (brake_applied)
                lead_v = std::max(
                    0.0, lead_v - scenario_.lead.brake_decel * dt);
            lead_s += lead_v * dt;
        }

        bool occluded = false;
        for (const auto& event : scenario_.events) {
            if (event.name == "camera_occluded" && t >= event.t &&
                t <= event.t + event.duration) {
                occluded = true;
            }
        }

        if (!aeb_started && t >= scenario_.lead.brake_t)
            aeb_started = true;
        if (aeb_started && !aeb_finished && v <= 0.05)
            aeb_finished = true;
        const bool aeb_active = aeb_started && !aeb_finished;

        Ego_sample sample;
        sample.t = t;
        sample.x = x;
        sample.y = y;
        sample.yaw = yaw;
        sample.v = v;
        sample.ax = ax;
        sample.ay = ay;
        sample.yaw_rate = yaw_rate;
        sample.steer = steer;
        sample.lux = lux;
        sample.bump = bump;
        sample.ego_s = ego_s;
        sample.lead_s = lead_s;
        sample.lead_v = lead_v;
        sample.lead_distance = std::max(0.0, lead_s - ego_s);
        sample.gnss_fix = segment->gnss;
        sample.camera_front_occluded = occluded;
        sample.aeb_active = aeb_active;
        sample.epoch_ns = epoch_ns_;
        sample.stamp_ns =
            epoch_ns_ + static_cast<std::uint64_t>(t * 1e9);

        std::vector<Scenario_event> fired;
        {
            const std::lock_guard<std::mutex> lock{mutex_};
            state_ = sample;
            for (std::size_t i = 0; i < scenario_.events.size(); ++i) {
                if (!fired_[i] && t >= scenario_.events[i].t) {
                    fired_[i] = true;
                    fired.push_back(scenario_.events[i]);
                }
            }
        }
        ready_.store(true, std::memory_order_release);

        for (const auto& event : fired) {
            if (callback_)
                callback_(event);
        }

        ++step;
        const auto target =
            start + std::chrono::duration_cast<std::chrono::steady_clock::duration>(
                        std::chrono::duration<double>{static_cast<double>(step) * dt});
        std::this_thread::sleep_until(target);
    }

    stop_.store(true, std::memory_order_release);
}

}  // namespace valley_drive
