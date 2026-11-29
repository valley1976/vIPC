// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

// 示例使用的 Foxglove 消息类型。
// 字段与 common/message/foxglove/ 下的 schema 对应：
//   foxglove.RawImage
//   foxglove.LaserScan
//   foxglove.Imu
// 序列化在 common/foxglove_json.h，MCAP schema 在构建时嵌入。

#include <array>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

namespace foxglove {

struct Timestamp
{
    std::uint32_t sec = 0;
    std::uint32_t nsec = 0;

    static Timestamp now()
    {
        const auto time = std::chrono::system_clock::now();
        const auto seconds =
            std::chrono::time_point_cast<std::chrono::seconds>(time);
        const auto nanos =
            std::chrono::duration_cast<std::chrono::nanoseconds>(time -
                                                                 seconds);
        Timestamp result;
        result.sec = static_cast<std::uint32_t>(seconds.time_since_epoch().count());
        result.nsec = static_cast<std::uint32_t>(nanos.count());
        return result;
    }
};

struct Vector3
{
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
};

struct Quaternion
{
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double w = 1.0;
};

struct Pose
{
    Vector3 position;
    Quaternion orientation;
};

struct RawImage
{
    Timestamp timestamp;
    std::string frame_id;
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::string encoding;
    std::uint32_t step = 0;
    std::vector<std::uint8_t> data;
};

struct LaserScan
{
    Timestamp timestamp;
    std::string frame_id;
    Pose pose;
    double start_angle = 0.0;
    double end_angle = 0.0;
    std::vector<double> ranges;
    std::vector<double> intensities;
};

struct Imu
{
    Timestamp timestamp;
    std::string frame_id;
    Quaternion orientation;
    Vector3 angular_velocity;
    Vector3 linear_acceleration;
    std::array<double, 9> orientation_covariance{};
    std::array<double, 9> angular_velocity_covariance{};
    std::array<double, 9> linear_acceleration_covariance{};
};

}  // namespace foxglove
