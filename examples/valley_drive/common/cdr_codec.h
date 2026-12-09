// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#pragma once

#include <cstddef>
#include <cstdint>

#include "common/foxglove_messages.h"

#ifdef VALLEY_DRIVE_HAVE_FOXGLOVE_MESSAGES
#include <foxglove/schemas/ros2/LaserScan.hpp>
#include <foxglove/schemas/ros2/RawImage.hpp>
#endif

#ifdef VALLEY_DRIVE_USE_FASTCDR
#include <fastcdr/Cdr.h>
#include <fastcdr/CdrEncoding.hpp>
#include <fastcdr/FastBuffer.h>
#endif

namespace valley_drive {

#ifdef VALLEY_DRIVE_USE_FASTCDR
inline bool encode_fastcdr(
    const foxglove::schemas::ros2::RawImage& message, std::uint8_t* data,
    std::size_t capacity, std::size_t* written);
inline bool encode_fastcdr(
    const foxglove::schemas::ros2::LaserScan& message, std::uint8_t* data,
    std::size_t capacity, std::size_t* written);
#endif

// 默认后端：使用 foxglove-messages 生成的 XCDR1 编码器。
// 打开 VALLEY_DRIVE_USE_FASTCDR 后，为相机/LiDAR 消息切换到 Fast CDR。
template<typename Message>
bool encode_cdr(const Message& message, std::uint8_t* data,
                std::size_t capacity, std::size_t* written)
{
#ifdef VALLEY_DRIVE_USE_FASTCDR
    return encode_fastcdr(message, data, capacity, written);
#else
    return message.encode(data, capacity, written);
#endif
}

#ifdef VALLEY_DRIVE_USE_FASTCDR
inline bool encode_fastcdr(const foxglove::schemas::ros2::RawImage& message,
                           std::uint8_t* data, std::size_t capacity,
                           std::size_t* written)
{
    if (data == nullptr || capacity == 0 || written == nullptr)
        return false;
    try {
        eprosima::fastcdr::FastBuffer buffer(
            reinterpret_cast<char*>(data), capacity);
        eprosima::fastcdr::Cdr cdr(
            buffer, eprosima::fastcdr::Cdr::DEFAULT_ENDIAN,
            eprosima::fastcdr::CdrVersion::XCDRv1);
        cdr.serialize_encapsulation();
        cdr << message.timestamp.sec;
        cdr << message.timestamp.nanosec;
        cdr << message.frame_id;
        cdr << message.width;
        cdr << message.height;
        cdr << message.encoding;
        cdr << message.step;
        cdr << message.data;
        *written = cdr.get_serialized_data_length();
        return *written <= capacity;
    } catch (const std::exception&) {
        return false;
    }
}

inline bool encode_fastcdr(const foxglove::schemas::ros2::LaserScan& message,
                           std::uint8_t* data, std::size_t capacity,
                           std::size_t* written)
{
    if (data == nullptr || capacity == 0 || written == nullptr)
        return false;
    try {
        eprosima::fastcdr::FastBuffer buffer(
            reinterpret_cast<char*>(data), capacity);
        eprosima::fastcdr::Cdr cdr(
            buffer, eprosima::fastcdr::Cdr::DEFAULT_ENDIAN,
            eprosima::fastcdr::CdrVersion::XCDRv1);
        cdr.serialize_encapsulation();
        cdr << message.timestamp.sec;
        cdr << message.timestamp.nanosec;
        cdr << message.frame_id;
        cdr << message.pose.position.x;
        cdr << message.pose.position.y;
        cdr << message.pose.position.z;
        cdr << message.pose.orientation.x;
        cdr << message.pose.orientation.y;
        cdr << message.pose.orientation.z;
        cdr << message.pose.orientation.w;
        cdr << message.start_angle;
        cdr << message.end_angle;
        cdr << message.ranges;
        cdr << message.intensities;
        *written = cdr.get_serialized_data_length();
        return *written <= capacity;
    } catch (const std::exception&) {
        return false;
    }
}
#endif

}  // namespace valley_drive
