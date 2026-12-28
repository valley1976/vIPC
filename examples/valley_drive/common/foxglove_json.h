// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include "common/foxglove_messages.h"

#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>

namespace foxglove {

inline std::string base64_encode(const std::vector<std::uint8_t>& data)
{
    static constexpr char table[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

    std::string result;
    result.reserve((data.size() + 2) / 3 * 4);
    for (std::size_t i = 0; i < data.size(); i += 3) {
        const std::uint32_t a = data[i];
        const std::uint32_t b = i + 1 < data.size() ? data[i + 1] : 0;
        const std::uint32_t c = i + 2 < data.size() ? data[i + 2] : 0;
        const std::uint32_t value = (a << 16) | (b << 8) | c;

        result.push_back(table[(value >> 18) & 0x3f]);
        result.push_back(table[(value >> 12) & 0x3f]);
        result.push_back(i + 1 < data.size() ? table[(value >> 6) & 0x3f] : '=');
        result.push_back(i + 2 < data.size() ? table[value & 0x3f] : '=');
    }
    return result;
}

inline nlohmann::json to_json(const Timestamp& timestamp)
{
    return nlohmann::json{{"sec", timestamp.sec}, {"nsec", timestamp.nsec}};
}

inline nlohmann::json to_json(const Vector3& value)
{
    return nlohmann::json{{"x", value.x}, {"y", value.y}, {"z", value.z}};
}

inline nlohmann::json to_json(const Quaternion& value)
{
    return nlohmann::json{
        {"x", value.x}, {"y", value.y}, {"z", value.z}, {"w", value.w}};
}

inline nlohmann::json to_json(const Pose& pose)
{
    return nlohmann::json{{"position", to_json(pose.position)},
                          {"orientation", to_json(pose.orientation)}};
}

inline nlohmann::json to_json(const RawImage& message)
{
    return nlohmann::json{
        {"timestamp", to_json(message.timestamp)},
        {"frame_id", message.frame_id},
        {"width", message.width},
        {"height", message.height},
        {"encoding", message.encoding},
        {"step", message.step},
        {"data", base64_encode(message.data)},
    };
}

inline nlohmann::json to_json(const LaserScan& message)
{
    return nlohmann::json{
        {"timestamp", to_json(message.timestamp)},
        {"frame_id", message.frame_id},
        {"pose", to_json(message.pose)},
        {"start_angle", message.start_angle},
        {"end_angle", message.end_angle},
        {"ranges", message.ranges},
        {"intensities", message.intensities},
    };
}

inline nlohmann::json to_json(const RadarScan& message)
{
    nlohmann::json points = nlohmann::json::array();
    for (const auto& point : message.points) {
        points.push_back({{"position", to_json(point.position)},
                          {"velocity", to_json(point.velocity)},
                          {"rcs", point.rcs}});
    }
    return nlohmann::json{
        {"timestamp", to_json(message.timestamp)},
        {"frame_id", message.frame_id},
        {"points", std::move(points)},
    };
}

inline nlohmann::json to_json(const Imu& message)
{
    return nlohmann::json{
        {"timestamp", to_json(message.timestamp)},
        {"frame_id", message.frame_id},
        {"orientation", to_json(message.orientation)},
        {"angular_velocity", to_json(message.angular_velocity)},
        {"linear_acceleration", to_json(message.linear_acceleration)},
        {"orientation_covariance", message.orientation_covariance},
        {"angular_velocity_covariance", message.angular_velocity_covariance},
        {"linear_acceleration_covariance",
         message.linear_acceleration_covariance},
    };
}

inline nlohmann::json to_json(const LocationFix& message)
{
    nlohmann::json metadata = nlohmann::json::array();
    for (const auto& item : message.metadata)
        metadata.push_back({{"key", item.key}, {"value", item.value}});

    return nlohmann::json{
        {"timestamp", to_json(message.timestamp)},
        {"frame_id", message.frame_id},
        {"latitude", message.latitude},
        {"longitude", message.longitude},
        {"altitude", message.altitude},
        {"position_covariance", message.position_covariance},
        {"position_covariance_type", message.position_covariance_type},
        {"heading", message.heading},
        {"velocity", to_json(message.velocity)},
        {"color", {{"r", message.color.r},
                   {"g", message.color.g},
                   {"b", message.color.b},
                   {"a", message.color.a}}},
        {"metadata", std::move(metadata)},
    };
}

inline nlohmann::json to_json(const Odometry& message)
{
    nlohmann::json metadata = nlohmann::json::array();
    for (const auto& item : message.metadata)
        metadata.push_back({{"key", item.key}, {"value", item.value}});

    return nlohmann::json{
        {"timestamp", to_json(message.timestamp)},
        {"frame_id", message.frame_id},
        {"body_frame_id", message.body_frame_id},
        {"pose", to_json(message.pose)},
        {"linear_velocity", to_json(message.linear_velocity)},
        {"angular_velocity", to_json(message.angular_velocity)},
        {"pose_covariance", message.pose_covariance},
        {"velocity_covariance", message.velocity_covariance},
        {"metadata", std::move(metadata)},
    };
}

inline nlohmann::json to_json(const JointState& message)
{
    return nlohmann::json{
        {"name", message.name},
        {"position", message.position},
        {"velocity", message.velocity},
        {"acceleration", message.acceleration},
        {"effort", message.effort},
    };
}

inline nlohmann::json to_json(const Log& message)
{
    return nlohmann::json{
        {"timestamp", to_json(message.timestamp)},
        {"level", message.level},
        {"message", message.message},
        {"name", message.name},
        {"file", message.file},
        {"line", message.line},
    };
}

}  // namespace foxglove
