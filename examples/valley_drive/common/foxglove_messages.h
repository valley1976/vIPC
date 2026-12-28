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

struct Radar_point
{
    Vector3 position;
    Vector3 velocity;
    double rcs = 0.0;
};

struct RadarScan
{
    Timestamp timestamp;
    std::string frame_id;
    std::vector<Radar_point> points;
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

struct Key_value
{
    std::string key;
    std::string value;
};

struct Color
{
    double r = 0.0;
    double g = 1.0;
    double b = 0.0;
    double a = 1.0;
};

struct LocationFix
{
    Timestamp timestamp;
    std::string frame_id = "gnss";
    double latitude = 0.0;
    double longitude = 0.0;
    double altitude = 0.0;
    std::array<double, 9> position_covariance{};
    int position_covariance_type = 2;  // DIAGONAL_KNOWN
    double heading = 0.0;
    Vector3 velocity;
    Color color;
    std::vector<Key_value> metadata;
};

struct Odometry
{
    Timestamp timestamp;
    std::string frame_id = "map";
    std::string body_frame_id = "base_link";
    Pose pose;
    Vector3 linear_velocity;
    Vector3 angular_velocity;
    std::array<double, 9> pose_covariance{};
    std::array<double, 9> velocity_covariance{};
    std::vector<Key_value> metadata;
};

struct JointState
{
    std::string name = "steering_column";
    double position = 0.0;
    double velocity = 0.0;
    double acceleration = 0.0;
    double effort = 0.0;
};

struct Log
{
    Timestamp timestamp;
    int level = 2;
    std::string message;
    std::string name;
    std::string file;
    int line = 0;
};

}  // namespace foxglove
