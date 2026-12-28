// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#include "common/cdr_codec.h"
#include "common/ego_model.h"
#include "common/foxglove_json.h"
#include "common/foxglove_messages.h"
#include "common/scenario.h"

#include "data/recorder.h"
#include "data/recorder_config.h"
#include "data/trigger.h"
#include "data/trigger_sink.h"

#if __has_include("data/recorder_control.h")
#include "data/recorder_control.h"
#define VALLEY_DRIVE_HAVE_RECORDER_CONTROL 1
#else
#define VALLEY_DRIVE_HAVE_RECORDER_CONTROL 0
#endif

#include "exec/cyclic_task.hpp"
#include "exec/initializer.h"
#include "ipc/channel.h"
#include "ipc/event.h"
#include "ipc/notification.h"
#include "serve/event_loop.h"

#include "foxglove_schemas.h"

#ifdef VALLEY_DRIVE_HAVE_FOXGLOVE_MESSAGES
#include <foxglove/schemas/ros2/LaserScan.hpp>
#include <foxglove/schemas/ros2/RawImage.hpp>
#endif

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <iterator>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <nlohmann/json.hpp>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <type_traits>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

using namespace std::chrono_literals;
using valley_drive::Ego_sample;
using valley_drive::Origin;

template <typename Sink, typename Loop, typename = void>
struct Has_external_loop_start : std::false_type
{
};

template <typename Sink, typename Loop>
struct Has_external_loop_start<
    Sink, Loop,
    std::void_t<decltype(std::declval<Sink&>().start(
        std::declval<Loop&>()))>> : std::true_type
{
};
using valley_drive::Scenario_event;

constexpr double kPi = 3.14159265358979323846;
constexpr std::size_t kCameraWidth = 640;
constexpr std::size_t kCameraHeight = 480;
constexpr double kWheelBase = 2.7;
constexpr double kRoadHalfWidth = 3.5;
constexpr double kLeadHalfLength = 2.2;
constexpr double kLeadHalfWidth = 0.9;
#ifdef VALLEY_DRIVE_HAVE_FOXGLOVE_MESSAGES
// ROS 2 LaserScan 用 NaN 表示无回波；JSON 回退不支持 NaN，使用 0 哨兵。
constexpr double kNoReturn = std::numeric_limits<double>::quiet_NaN();
#else
constexpr double kNoReturn = 0.0;
#endif

const std::vector<std::string> kTopics = {
    "/sensor/camera_front", "/sensor/camera_near",
    "/sensor/camera_left",  "/sensor/camera_right",
    "/sensor/imu",          "/sensor/lidar",
    "/sensor/gnss",         "/vehicle/ego_state",
    "/vehicle/chassis",     "/event/driving_event",
};

const std::vector<std::string> kRecordedTopics = {
    "/sensor/camera_front", "/sensor/camera_near",
    "/sensor/camera_left",  "/sensor/camera_right",
    "/sensor/imu",          "/sensor/lidar",
    "/sensor/gnss",         "/vehicle/ego_state",
    "/vehicle/chassis",
};

const std::vector<std::string> kCameraTopics = {
    "/sensor/camera_front", "/sensor/camera_near",
    "/sensor/camera_left",  "/sensor/camera_right",
};

const std::vector<std::string> kVehicleTopics = {
    "/sensor/imu", "/sensor/gnss", "/vehicle/ego_state",
    "/vehicle/chassis",
};

enum class Run_mode
{
    demo,
    l3,
};

const std::vector<std::string> kL3CameraTopics = {
    "/sensor/camera_front_center", "/sensor/camera_front_left",
    "/sensor/camera_front_right",  "/sensor/camera_left",
    "/sensor/camera_right",        "/sensor/camera_rear_left",
    "/sensor/camera_rear_right",   "/sensor/camera_rear_center",
};

const std::vector<std::string> kL3LidarTopics = {
    "/sensor/lidar_front_roof", "/sensor/lidar_rear_roof",
};

const std::vector<std::string> kL3RadarTopics = {
    "/sensor/radar_front_long",  "/sensor/radar_front_left",
    "/sensor/radar_front_right", "/sensor/radar_rear_left",
    "/sensor/radar_rear_right",
};

const std::vector<std::string> kL3RecordedTopics = {
    "/sensor/camera_front_center", "/sensor/camera_front_left",
    "/sensor/camera_front_right",  "/sensor/camera_left",
    "/sensor/camera_right",        "/sensor/camera_rear_left",
    "/sensor/camera_rear_right",   "/sensor/camera_rear_center",
    "/sensor/lidar_front_roof",    "/sensor/lidar_rear_roof",
    "/sensor/radar_front_long",    "/sensor/radar_front_left",
    "/sensor/radar_front_right",   "/sensor/radar_rear_left",
    "/sensor/radar_rear_right",    "/sensor/imu",
    "/sensor/gnss",                "/vehicle/ego_state",
    "/vehicle/chassis",
};

const std::vector<std::string> kL3Topics = {
    "/sensor/camera_front_center", "/sensor/camera_front_left",
    "/sensor/camera_front_right",  "/sensor/camera_left",
    "/sensor/camera_right",        "/sensor/camera_rear_left",
    "/sensor/camera_rear_right",   "/sensor/camera_rear_center",
    "/sensor/lidar_front_roof",    "/sensor/lidar_rear_roof",
    "/sensor/radar_front_long",    "/sensor/radar_front_left",
    "/sensor/radar_front_right",   "/sensor/radar_rear_left",
    "/sensor/radar_rear_right",    "/sensor/imu",
    "/sensor/gnss",                "/vehicle/ego_state",
    "/vehicle/chassis",            "/event/driving_event",
};

struct Run_profile
{
    Run_mode mode = Run_mode::demo;
    const std::vector<std::string>* topics = &kTopics;
    const std::vector<std::string>* recorded = &kRecordedTopics;
    const std::vector<std::string>* cameras = &kCameraTopics;
    const std::vector<std::string>* lidars = nullptr;
    const std::vector<std::string>* radars = nullptr;
    const std::vector<std::string>* vehicles = &kVehicleTopics;
    std::size_t camera_width = kCameraWidth;
    std::size_t camera_height = kCameraHeight;
    double camera_hz = 10.0;
    double lidar_hz = 10.0;
    double radar_hz = 20.0;
    double gnss_hz = 5.0;
    std::size_t lidar_points = 360;
};

const std::vector<std::string> kDemoLidarTopics = {"/sensor/lidar"};

Run_profile profile_for(Run_mode mode)
{
    Run_profile profile;
    profile.mode = mode;
    if (mode == Run_mode::l3) {
        profile.topics = &kL3Topics;
        profile.recorded = &kL3RecordedTopics;
        profile.cameras = &kL3CameraTopics;
        profile.lidars = &kL3LidarTopics;
        profile.radars = &kL3RadarTopics;
        profile.camera_width = 1280;
        profile.camera_height = 720;
        profile.camera_hz = 15.0;
        profile.lidar_hz = 10.0;
        profile.radar_hz = 20.0;
        profile.gnss_hz = 10.0;
        profile.lidar_points = 2048;
    } else {
        profile.lidars = &kDemoLidarTopics;
    }
    return profile;
}

const std::vector<std::string>& topics_for(Run_mode mode)
{
    return *profile_for(mode).topics;
}

std::string camera_frame_id(const std::string& topic)
{
    const auto slash = topic.rfind('/');
    return slash == std::string::npos ? topic : topic.substr(slash + 1);
}

std::string lidar_frame_id(const std::string& topic)
{
    const auto slash = topic.rfind('/');
    return slash == std::string::npos ? topic : topic.substr(slash + 1);
}

std::size_t topic_index(const std::vector<std::string>& topics,
                        const std::string& name)
{
    const auto it = std::find(topics.begin(), topics.end(), name);
    return it == topics.end() ? topics.size()
                              : static_cast<std::size_t>(it - topics.begin());
}

std::uint64_t now_ns()
{
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());
}

foxglove::Timestamp timestamp_from_ns(std::uint64_t ns)
{
    foxglove::Timestamp timestamp;
    timestamp.sec = static_cast<std::uint32_t>(ns / 1000000000ULL);
    timestamp.nsec = static_cast<std::uint32_t>(ns % 1000000000ULL);
    return timestamp;
}

std::uint64_t jittered_stamp_from(std::uint64_t base, std::mt19937& generator,
                                  double jitter_ms)
{
    std::normal_distribution<double> distribution{0.0, jitter_ms};
    const auto delta = static_cast<long long>(distribution(generator) * 1e6);
    const auto value = static_cast<long long>(base) + delta;
    return value > 0 ? static_cast<std::uint64_t>(value) : base;
}

std::uint64_t grid_stamp(const Ego_sample& sample, double hz)
{
    const double grid = std::round(sample.t * hz) / hz;
    return sample.epoch_ns +
           static_cast<std::uint64_t>(std::llround(grid * 1e9));
}

struct Topic_schema
{
    std::string name;
    std::string encoding;
    std::string data;
    std::string message_encoding;
};

Topic_schema json_schema(const char* name, std::string_view data)
{
    return {name, "jsonschema", std::string{data}, "json"};
}

#ifdef VALLEY_DRIVE_HAVE_FOXGLOVE_MESSAGES
Topic_schema ros2_schema(const foxglove::Schema& schema,
                         std::string_view message_encoding)
{
    return {std::string{schema.name}, std::string{schema.encoding},
            std::string{reinterpret_cast<const char*>(schema.data),
                        schema.data_len},
            std::string{message_encoding}};
}
#endif

Topic_schema schema_for(const std::string& topic)
{
    if (topic.rfind("/sensor/camera_", 0) == 0) {
#ifdef VALLEY_DRIVE_HAVE_FOXGLOVE_MESSAGES
        return ros2_schema(foxglove::schemas::ros2::RawImage::schema(),
                           foxglove::schemas::ros2::RawImage::message_encoding());
#else
        return json_schema("foxglove.RawImage", foxglove_schemas::raw_image);
#endif
    }
    if (topic.rfind("/sensor/lidar", 0) == 0) {
#ifdef VALLEY_DRIVE_HAVE_FOXGLOVE_MESSAGES
        return ros2_schema(
            foxglove::schemas::ros2::LaserScan::schema(),
            foxglove::schemas::ros2::LaserScan::message_encoding());
#else
        return json_schema("foxglove.LaserScan",
                           foxglove_schemas::laser_scan);
#endif
    }
    if (topic.rfind("/sensor/radar_", 0) == 0) {
        return json_schema("foxglove.RadarScan",
                           foxglove_schemas::radar_scan);
    }
    if (topic == "/sensor/imu")
        return json_schema("foxglove.Imu", foxglove_schemas::imu);
    if (topic == "/sensor/gnss")
        return json_schema("foxglove.LocationFix",
                           foxglove_schemas::location_fix);
    if (topic == "/vehicle/ego_state")
        return json_schema("foxglove.Odometry", foxglove_schemas::odometry);
    if (topic == "/vehicle/chassis")
        return json_schema("foxglove.JointState",
                           foxglove_schemas::joint_state);
    if (topic == "/event/driving_event")
        return json_schema("foxglove.Log", foxglove_schemas::log);
    return {};
}

bool publish_json(exec::Publisher& publisher, const nlohmann::json& message)
{
    const std::string payload = message.dump();
    auto chunk = publisher.acquire_chunk();
    if (!chunk || payload.size() > chunk->capacity())
        return false;
    std::memcpy(chunk->data(), payload.data(), payload.size());
    chunk->set_size(payload.size());
    chunk->set_publish_time_ns(now_ns());
    return publisher.publish(std::move(*chunk));
}

#ifdef VALLEY_DRIVE_HAVE_FOXGLOVE_MESSAGES
template <typename Message>
bool publish_cdr(exec::Publisher& publisher, const Message& message)
{
    auto chunk = publisher.acquire_chunk();
    if (!chunk)
        return false;
    std::size_t written = 0;
    if (!valley_drive::encode_cdr(
            message, static_cast<std::uint8_t*>(chunk->data()),
            chunk->capacity(), &written) ||
        written > chunk->capacity()) {
        return false;
    }
    chunk->set_size(written);
    chunk->set_publish_time_ns(now_ns());
    return publisher.publish(std::move(*chunk));
}

foxglove::schemas::ros2::RawImage to_ros2(const foxglove::RawImage& source)
{
    foxglove::schemas::ros2::RawImage message;
    message.timestamp.sec = static_cast<std::int32_t>(source.timestamp.sec);
    message.timestamp.nanosec = source.timestamp.nsec;
    message.frame_id = source.frame_id;
    message.width = source.width;
    message.height = source.height;
    message.encoding = source.encoding;
    message.step = source.step;
    message.data = source.data;
    return message;
}

foxglove::schemas::ros2::LaserScan to_ros2(const foxglove::LaserScan& source)
{
    foxglove::schemas::ros2::LaserScan message;
    message.timestamp.sec = static_cast<std::int32_t>(source.timestamp.sec);
    message.timestamp.nanosec = source.timestamp.nsec;
    message.frame_id = source.frame_id;
    message.pose.position.x = source.pose.position.x;
    message.pose.position.y = source.pose.position.y;
    message.pose.position.z = source.pose.position.z;
    message.pose.orientation.x = source.pose.orientation.x;
    message.pose.orientation.y = source.pose.orientation.y;
    message.pose.orientation.z = source.pose.orientation.z;
    message.pose.orientation.w = source.pose.orientation.w;
    message.start_angle = source.start_angle;
    message.end_angle = source.end_angle;
    message.ranges = source.ranges;
    message.intensities = source.intensities;
    return message;
}
#endif

template <typename Function>
void run_periodic(double hz, const std::atomic<bool>& stop, Function function)
{
    using clock = std::chrono::steady_clock;
    const auto period = std::chrono::microseconds{
        static_cast<long long>(1000000.0 / hz)};
    auto next = clock::now();
    while (!stop.load(std::memory_order_acquire)) {
        function();
        next += period;
        std::this_thread::sleep_until(next);
    }
}

struct Options
{
    std::string role;
    std::string application = "valley-drive";
    std::string socket_dir = "/tmp";
    std::string storage = ".";
    std::string scenario;
#ifdef _WIN32
    std::string trigger_address = "ipc://vIPC-trigger-valley-drive";
#else
    std::string trigger_address =
        "ipc:///tmp/vIPC-trigger-valley-drive.sock";
#endif
    std::string control_address;
    std::string mode = "demo";
    int duration_sec = 30;
};

void usage(const char* exe)
{
    std::printf(
        "usage: %s <broker|sensor|processor|recorder> [options]\n"
        "  --application NAME   supervisor application (default valley-drive)\n"
        "  --socket-dir DIR     POSIX supervisor socket directory (default /tmp)\n"
        "  --duration N         run seconds (default 30)\n"
        "  --scenario FILE      scenario.json path (sensor)\n"
        "  --storage DIR        recorder output directory\n"
        "  --trigger-address A  trigger sink/client address\n"
        "  --control-address A  recorder control endpoint (workbench)\n"
        "  --mode demo|l3       sensor profile (default demo)\n",
        exe);
}

Options parse_args(int argc, char** argv)
{
    if (argc < 2) {
        usage(argv[0]);
        std::exit(2);
    }
    Options options;
    options.role = argv[1];
    for (int i = 2; i < argc; ++i) {
        const std::string arg = argv[i];
        const auto value = [&](const char* name) {
            if (i + 1 >= argc) {
                std::fprintf(stderr, "missing %s\n", name);
                std::exit(2);
            }
            return std::string{argv[++i]};
        };
        if (arg == "--application")
            options.application = value("--application");
        else if (arg == "--socket-dir")
            options.socket_dir = value("--socket-dir");
        else if (arg == "--duration")
            options.duration_sec = std::stoi(value("--duration"));
        else if (arg == "--scenario")
            options.scenario = value("--scenario");
        else if (arg == "--storage")
            options.storage = value("--storage");
        else if (arg == "--trigger-address")
            options.trigger_address = value("--trigger-address");
        else if (arg == "--control-address")
            options.control_address = value("--control-address");
        else if (arg == "--mode")
            options.mode = value("--mode");
        else if (arg == "--help" || arg == "-h") {
            usage(argv[0]);
            std::exit(0);
        } else {
            std::fprintf(stderr, "unknown arg: %s\n", arg.c_str());
            std::exit(2);
        }
    }
    if (options.control_address.empty()) {
#ifdef _WIN32
        options.control_address =
            "ipc://vIPC-recorder-control-" + options.application;
#else
        options.control_address =
            "ipc:///tmp/vIPC-recorder-control-" + options.application + ".sock";
#endif
    }
    return options;
}

foxglove::Quaternion yaw_quaternion(double yaw)
{
    foxglove::Quaternion quaternion;
    quaternion.x = 0.0;
    quaternion.y = 0.0;
    quaternion.z = std::sin(yaw * 0.5);
    quaternion.w = std::cos(yaw * 0.5);
    return quaternion;
}

struct Image_base
{
    std::size_t width = 0;
    std::size_t height = 0;
    std::vector<std::uint8_t> data;
};

std::vector<std::uint8_t> make_image_data(const Ego_sample& sample,
                                          std::size_t width,
                                          std::size_t height,
                                          std::uint64_t frame_key)
{
    std::vector<std::uint8_t> data(width * height);
    const double exposure = std::clamp(sample.lux / 12000.0, 0.0, 1.0);
    const double base = sample.lux < 300.0
                            ? 0.08
                            : 0.35 + 0.65 * exposure;
    const int stripe_period =
        std::max(2, static_cast<int>(42.0 / (1.0 + sample.v * 0.08)));
    const std::uint32_t frame_seed =
        static_cast<std::uint32_t>(frame_key * 2654435761u);

    for (std::size_t y = 0; y < height; ++y) {
        for (std::size_t x = 0; x < width; ++x) {
            const int stripe = static_cast<int>(
                (x + y * 3 + frame_seed) % stripe_period);
            const double stripe_value =
                static_cast<double>(stripe) / stripe_period - 0.5;
            std::uint32_t hash =
                static_cast<std::uint32_t>(x) * 374761393u +
                static_cast<std::uint32_t>(y) * 668265263u +
                frame_seed * 2246822519u;
            hash = (hash ^ (hash >> 13)) * 1274126177u;
            const double noise =
                static_cast<double>((hash >> 24) & 0xff) / 255.0 - 0.5;
            const double value =
                base * (0.90 + 0.10 * stripe_value) +
                noise * (1.0 - base) * 0.25;
            data[y * width + x] = static_cast<std::uint8_t>(
                std::lround(std::clamp(value, 0.0, 1.0) * 255.0));
        }
    }
    return data;
}

class Camera_frame_cache
{
public:
    std::shared_ptr<const Image_base> get(const Ego_sample& sample,
                                          std::size_t width,
                                          std::size_t height,
                                          double camera_hz)
    {
        const auto key = static_cast<std::uint64_t>(
            std::llround(sample.t * camera_hz));
        const std::lock_guard<std::mutex> lock{mutex_};
        const auto found = frames_.find(key);
        if (found != frames_.end())
            return found->second;

        auto frame = std::make_shared<Image_base>();
        frame->width = width;
        frame->height = height;
        frame->data = make_image_data(sample, width, height, key);

        const auto inserted = frames_.emplace(key, std::move(frame));
        while (frames_.size() > 8)
            frames_.erase(frames_.begin());
        return inserted.first->second;
    }

private:
    std::mutex mutex_;
    std::map<std::uint64_t, std::shared_ptr<const Image_base>> frames_;
};

foxglove::RawImage make_image(const Ego_sample& sample,
                              const std::string& frame_id,
                              std::size_t width, std::size_t height,
                              bool occluded, double camera_hz,
                              std::mt19937& generator,
                              const std::shared_ptr<const Image_base>& base)
{
    foxglove::RawImage image;
    image.timestamp = timestamp_from_ns(jittered_stamp_from(
        grid_stamp(sample, camera_hz), generator, 1.5));
    image.frame_id = frame_id;
    image.width = static_cast<std::uint32_t>(width);
    image.height = static_cast<std::uint32_t>(height);
    image.encoding = "mono8";
    image.step = static_cast<std::uint32_t>(width);
    if (base && base->width == width && base->height == height) {
        image.data = base->data;
    } else {
        image.data = make_image_data(sample, width, height,
                                     static_cast<std::uint64_t>(
                                         std::llround(sample.t * camera_hz)));
    }
    if (occluded)
        std::fill(image.data.begin(), image.data.end(), 0);
    return image;
}

foxglove::Imu make_imu(const Ego_sample& sample, std::mt19937& generator,
                       double& bias)
{
    std::normal_distribution<double> noise{0.0, 0.004};
    std::normal_distribution<double> accel_noise{0.0, 0.02};
    bias += 1e-4 * 0.005;
    const double bump_wave =
        sample.bump * 0.4 *
        std::sin(sample.t * 2.0 * kPi * 7.0);

    foxglove::Imu imu;
    imu.timestamp = timestamp_from_ns(jittered_stamp_from(sample.stamp_ns, generator, 0.2));
    imu.frame_id = "imu_link";
    imu.orientation = yaw_quaternion(sample.yaw);
    imu.angular_velocity.x = 0.0;
    imu.angular_velocity.y = 0.0;
    imu.angular_velocity.z = sample.yaw_rate + bias + noise(generator) +
                            bump_wave * 0.03;
    imu.linear_acceleration.x =
        sample.ax + accel_noise(generator) + sample.bump * 0.3 *
                                                std::sin(sample.t * 90.0);
    imu.linear_acceleration.y = sample.ay + accel_noise(generator);
    imu.linear_acceleration.z = 9.81 + sample.bump * 0.2;
    imu.orientation_covariance = {0.0025, 0, 0, 0, 0.0025, 0, 0, 0, 0.0025};
    imu.angular_velocity_covariance = {0.0004, 0, 0,
                                       0, 0.0004, 0,
                                       0, 0, 0.0004};
    imu.linear_acceleration_covariance = {0.01, 0, 0,
                                          0, 0.01, 0,
                                          0, 0, 0.01};
    return imu;
}

double ray_road_range(double angle, double curvature, double half_width)
{
    const double cosine = std::cos(angle);
    const double sine = std::sin(angle);
    double best = std::numeric_limits<double>::infinity();
    for (const double sign : {1.0, -1.0}) {
        const double a = 0.5 * curvature * cosine * cosine;
        const double b = -sine;
        const double c = sign * half_width;
        if (std::fabs(a) < 1e-9) {
            if (std::fabs(b) > 1e-9) {
                const double r = -c / b;
                if (r > 0.0)
                    best = std::min(best, r);
            }
            continue;
        }
        const double discriminant = b * b - 4.0 * a * c;
        if (discriminant < 0.0)
            continue;
        const double root = std::sqrt(discriminant);
        for (const double r : {(-b - root) / (2.0 * a),
                               (-b + root) / (2.0 * a)}) {
            if (r > 0.0)
                best = std::min(best, r);
        }
    }
    return best;
}

double ray_box_range(double angle, double lead_distance)
{
    const double dx = std::cos(angle);
    const double dy = std::sin(angle);
    const double min_x = lead_distance - kLeadHalfLength;
    const double max_x = lead_distance + kLeadHalfLength;
    const double min_y = -kLeadHalfWidth;
    const double max_y = kLeadHalfWidth;
    double tmin = 0.0;
    double tmax = std::numeric_limits<double>::infinity();
    const double origin[2] = {0.0, 0.0};
    const double direction[2] = {dx, dy};
    const double low[2] = {min_x, min_y};
    const double high[2] = {max_x, max_y};
    for (int axis = 0; axis < 2; ++axis) {
        if (std::fabs(direction[axis]) < 1e-9) {
            if (origin[axis] < low[axis] || origin[axis] > high[axis])
                return std::numeric_limits<double>::infinity();
            continue;
        }
        double t1 = (low[axis] - origin[axis]) / direction[axis];
        double t2 = (high[axis] - origin[axis]) / direction[axis];
        if (t1 > t2)
            std::swap(t1, t2);
        tmin = std::max(tmin, t1);
        tmax = std::min(tmax, t2);
    }
    return tmin <= tmax ? tmin : std::numeric_limits<double>::infinity();
}

foxglove::LaserScan make_scan(const Ego_sample& sample,
                              const std::string& frame_id,
                              std::size_t points,
                              std::mt19937& generator)
{
    foxglove::LaserScan scan;
    scan.timestamp = timestamp_from_ns(jittered_stamp_from(
        grid_stamp(sample, 10.0), generator, 0.5));
    scan.frame_id = frame_id;
    scan.start_angle = -kPi;
    scan.end_angle = kPi;
    scan.ranges.assign(points, 0.0);
    scan.intensities.assign(points, 0.0);

    const double curvature = std::tan(sample.steer) / kWheelBase;
    std::uniform_real_distribution<double> uniform{0.0, 1.0};
    for (std::size_t i = 0; i < points; ++i) {
        const double angle =
            -kPi + 2.0 * kPi * static_cast<double>(i) / points;
        double range = std::min(ray_road_range(angle, curvature,
                                               kRoadHalfWidth),
                                ray_box_range(angle, sample.lead_distance));
        if (range < 1.0 || range > 80.0)
            range = kNoReturn;
        if (std::isfinite(range) && range > 0.0 && sample.bump > 0.1 &&
            uniform(generator) < sample.bump * 0.2) {
            range = kNoReturn;
        }
        scan.ranges[i] = range;
        scan.intensities[i] =
            std::isfinite(range) && range > 0.0
                ? std::exp(-range / 35.0)
                : kNoReturn;
    }
    return scan;
}

foxglove::RadarScan make_radar(const Ego_sample& sample,
                               const std::string& frame_id,
                               std::mt19937& generator, std::size_t index)
{
    foxglove::RadarScan scan;
    scan.timestamp = timestamp_from_ns(jittered_stamp_from(
        grid_stamp(sample, 20.0), generator, 0.3));
    scan.frame_id = frame_id;
    std::uniform_real_distribution<double> noise{0.0, 0.15};
    const bool front = frame_id.find("front") != std::string::npos;
    for (std::size_t i = 0; i < 64; ++i) {
        const double lateral =
            (static_cast<double>(i) / 63.0 - 0.5) * 8.0;
        foxglove::Radar_point point;
        point.position.x = front ? sample.lead_distance
                                 : -std::max(4.0, sample.lead_distance);
        point.position.y = lateral + noise(generator);
        point.position.z = 0.4 + 0.1 * static_cast<double>(index);
        point.velocity.x = sample.v;
        point.velocity.y = sample.yaw_rate * point.position.x;
        point.rcs = 8.0 + 4.0 * std::sin(sample.t + lateral);
        scan.points.push_back(point);
    }
    return scan;
}

foxglove::LocationFix make_gnss(const Ego_sample& sample,
                                const Origin& origin,
                                foxglove::LocationFix& last_fix,
                                std::mt19937& generator)
{
    // GNSS 噪声是米；纬度/经度必须以度输出。2cm 不能直接加到 degrees 上。
    constexpr double kMetersPerDegreeLat = 111320.0;
    constexpr double kPositionSigmaMeters = 0.02;
    const double meters_per_degree_lng =
        kMetersPerDegreeLat * std::cos(origin.latitude * kPi / 180.0);
    std::normal_distribution<double> north_noise{
        0.0, kPositionSigmaMeters};
    std::normal_distribution<double> east_noise{
        0.0, kPositionSigmaMeters};
    std::normal_distribution<double> altitude_noise{
        0.0, kPositionSigmaMeters};

    foxglove::LocationFix fix;
    fix.timestamp = timestamp_from_ns(jittered_stamp_from(sample.stamp_ns, generator, 0.5));
    fix.frame_id = "gnss";
    fix.color = {0.2, 1.0, 0.2, 1.0};

    if (sample.gnss_fix) {
        // ENU 米 -> 经纬度度；速度保持 ENU m/s，heading 为顺时针北向角度。
        const double north = sample.y + north_noise(generator);
        const double east = sample.x + east_noise(generator);
        fix.latitude =
            origin.latitude + north / kMetersPerDegreeLat;
        fix.longitude =
            origin.longitude + east / meters_per_degree_lng;
        fix.altitude = origin.altitude + altitude_noise(generator);
        // position_covariance 单位是 m^2：0.0004 = (2cm)^2。
        fix.position_covariance = {0.0004, 0, 0, 0, 0.0004, 0, 0, 0, 0.0004};
        fix.position_covariance_type = 2;
        const double heading =
            std::fmod(kPi * 0.5 - sample.yaw, 2.0 * kPi);
        fix.heading = heading < 0.0 ? heading + 2.0 * kPi : heading;
        fix.velocity.x = std::cos(sample.yaw) * sample.v;
        fix.velocity.y = std::sin(sample.yaw) * sample.v;
        fix.metadata.push_back({"status", "FIX_3D"});
        // 只保存最近一次有效定位；NO_FIX 不能覆盖它。
        last_fix = fix;
    } else {
        // 隧道内保持最后一次有效定位：坐标和 heading 冻结，速度清零，
        // 协方差放大，并标记 NO_FIX。
        fix = last_fix;
        fix.frame_id = "gnss";
        fix.color = {0.2, 1.0, 0.2, 1.0};
        fix.timestamp = timestamp_from_ns(
            jittered_stamp_from(sample.stamp_ns, generator, 0.5));
        fix.position_covariance = {1e6, 0, 0, 0, 1e6, 0, 0, 0, 1e6};
        fix.position_covariance_type = 2;
        fix.heading = last_fix.heading;
        fix.velocity = {};
        fix.metadata.clear();
        fix.metadata.push_back({"status", "NO_FIX"});
    }
    return fix;
}

foxglove::Odometry make_odometry(const Ego_sample& sample)
{
    foxglove::Odometry odometry;
    odometry.timestamp = timestamp_from_ns(now_ns());
    odometry.frame_id = "map";
    odometry.body_frame_id = "base_link";
    odometry.pose.position.x = sample.x;
    odometry.pose.position.y = sample.y;
    odometry.pose.position.z = 0.0;
    odometry.pose.orientation = yaw_quaternion(sample.yaw);
    odometry.linear_velocity.x = sample.v;
    odometry.angular_velocity.z = sample.yaw_rate;
    odometry.pose_covariance = {0.01, 0, 0, 0, 0.01, 0, 0, 0, 0.01};
    odometry.velocity_covariance = {0.01, 0, 0, 0, 0.01, 0, 0, 0, 0.01};
    odometry.metadata = {
        {"steer", std::to_string(sample.steer)},
        {"aeb", sample.aeb_active ? "true" : "false"},
        {"lead_distance", std::to_string(sample.lead_distance)},
    };
    return odometry;
}

foxglove::JointState make_chassis(const Ego_sample& sample)
{
    foxglove::JointState joint;
    joint.name = "steering_column";
    joint.position = sample.steer;
    joint.velocity = sample.yaw_rate * 0.2;
    joint.acceleration = 0.0;
    joint.effort = sample.steer * 12.0 + sample.bump;
    return joint;
}

foxglove::Log make_log(const Scenario_event& event)
{
    foxglove::Log log;
    log.timestamp = timestamp_from_ns(now_ns());
    log.level = event.severity;
    log.message = "driving event: " + event.name;
    log.name = event.name;
    log.file = "scenario.json";
    log.line = 0;
    return log;
}

void run_sensor(const Options& options)
{
    const Run_mode mode =
        options.mode == "l3" ? Run_mode::l3 : Run_mode::demo;
    const auto scenario = valley_drive::Scenario::load(options.scenario);
    const Run_profile profile = profile_for(mode);
    const auto& topics = *profile.topics;
    std::vector<std::shared_ptr<exec::Publisher>> publishers;
    std::map<std::string, std::shared_ptr<exec::Publisher>> by_topic;
    publishers.reserve(topics.size());
    for (const auto& topic : topics) {
        auto publisher = exec::acquire_publisher(topic);
        if (!publisher) {
            std::fprintf(stderr, "publisher attach failed: %s\n",
                         topic.c_str());
            return;
        }
        by_topic.emplace(topic, publisher);
        publishers.push_back(std::move(publisher));
    }

    auto notification = exec::acquire_notification("FAULT");
    if (!notification || !ipc::Event::bind("FAULT", *notification))
        std::fprintf(stderr, "FAULT notification unavailable\n");

    std::atomic<bool> stop{false};
    std::vector<std::thread> threads;
    Camera_frame_cache camera_cache;

    auto event_publisher = by_topic.at("/event/driving_event");
    valley_drive::Ego_model model{
        scenario, [event_publisher](const valley_drive::Scenario_event& event) {
            const auto log = make_log(event);
            (void)publish_json(*event_publisher, foxglove::to_json(log));
            ipc::Event fault{"FAULT", event.name};
            fault.emit();
            std::printf("event: %s t=%.2f severity=%d\n",
                        event.name.c_str(), event.t, event.severity);
        }};

    std::this_thread::sleep_for(500ms);
    model.start();

    for (std::size_t i = 0; i < profile.cameras->size(); ++i) {
        const std::string topic = (*profile.cameras)[i];
        const std::string frame_id = camera_frame_id(topic);
        auto publisher = by_topic.at(topic);
        threads.emplace_back([&, i, topic, frame_id, publisher] {
            std::mt19937 generator{static_cast<std::uint32_t>(i + 11)};
            run_periodic(profile.camera_hz, stop, [&] {
                const auto sample = model.snapshot();
                const bool occluded =
                    i == 0 && sample.camera_front_occluded;
                std::uniform_real_distribution<double> drop{0.0, 1.0};
                if (!occluded && drop(generator) < 0.01)
                    return;
                const auto base = camera_cache.get(
                    sample, profile.camera_width, profile.camera_height,
                    profile.camera_hz);
                auto image = make_image(
                    sample, frame_id, profile.camera_width,
                    profile.camera_height, occluded, profile.camera_hz,
                    generator, base);
#ifdef VALLEY_DRIVE_HAVE_FOXGLOVE_MESSAGES
                (void)publish_cdr(*publisher, to_ros2(image));
#else
                (void)publish_json(*publisher, foxglove::to_json(image));
#endif
            });
        });
    }

    auto imu_publisher = by_topic.at("/sensor/imu");
    threads.emplace_back([&, imu_publisher] {
        std::mt19937 generator{37};
        double bias = 0.0;
        run_periodic(200, stop, [&] {
            const auto sample = model.snapshot();
            const auto imu = make_imu(sample, generator, bias);
            (void)publish_json(*imu_publisher, foxglove::to_json(imu));
        });
    });

    if (profile.lidars != nullptr) {
        for (std::size_t i = 0; i < profile.lidars->size(); ++i) {
            const std::string topic = (*profile.lidars)[i];
            const std::string frame_id = lidar_frame_id(topic);
            auto publisher = by_topic.at(topic);
            threads.emplace_back([&, i, frame_id, publisher] {
                std::mt19937 generator{
                    static_cast<std::uint32_t>(53 + i)};
                run_periodic(profile.lidar_hz, stop, [&] {
                    const auto sample = model.snapshot();
                    const auto scan = make_scan(
                        sample, frame_id, profile.lidar_points, generator);
#ifdef VALLEY_DRIVE_HAVE_FOXGLOVE_MESSAGES
                    (void)publish_cdr(*publisher, to_ros2(scan));
#else
                    (void)publish_json(*publisher,
                                       foxglove::to_json(scan));
#endif
                });
            });
        }
    }

    if (profile.radars != nullptr) {
        for (std::size_t i = 0; i < profile.radars->size(); ++i) {
            const std::string topic = (*profile.radars)[i];
            const std::string frame_id = camera_frame_id(topic);
            auto publisher = by_topic.at(topic);
            threads.emplace_back([&, i, frame_id, publisher] {
                std::mt19937 generator{
                    static_cast<std::uint32_t>(101 + i)};
                run_periodic(profile.radar_hz, stop, [&] {
                    const auto sample = model.snapshot();
                    const auto scan =
                        make_radar(sample, frame_id, generator, i);
                    (void)publish_json(*publisher,
                                       foxglove::to_json(scan));
                });
            });
        }
    }

    auto gnss_publisher = by_topic.at("/sensor/gnss");
    threads.emplace_back([&, gnss_publisher] {
        std::mt19937 generator{71};
        foxglove::LocationFix last_fix;
        last_fix.latitude = scenario.origin.latitude;
        last_fix.longitude = scenario.origin.longitude;
        last_fix.altitude = scenario.origin.altitude;
        run_periodic(profile.gnss_hz, stop, [&] {
            const auto sample = model.snapshot();
            const auto fix =
                make_gnss(sample, scenario.origin, last_fix, generator);
            (void)publish_json(*gnss_publisher, foxglove::to_json(fix));
        });
    });

    auto ego_publisher = by_topic.at("/vehicle/ego_state");
    threads.emplace_back([&, ego_publisher] {
        run_periodic(100, stop, [&] {
            const auto sample = model.snapshot();
            (void)publish_json(*ego_publisher,
                               foxglove::to_json(make_odometry(sample)));
        });
    });

    auto chassis_publisher = by_topic.at("/vehicle/chassis");
    threads.emplace_back([&, chassis_publisher] {
        double last_steer = 0.0;
        std::uint64_t last_stamp = 0;
        run_periodic(50, stop, [&] {
            const auto sample = model.snapshot();
            auto joint = make_chassis(sample);
            if (last_stamp != 0 && sample.stamp_ns > last_stamp) {
                joint.velocity =
                    (sample.steer - last_steer) /
                    (static_cast<double>(sample.stamp_ns - last_stamp) / 1e9);
            }
            last_steer = sample.steer;
            last_stamp = sample.stamp_ns;
            (void)publish_json(*chassis_publisher,
                               foxglove::to_json(joint));
        });
    });

    const double run_seconds =
        std::max<double>(options.duration_sec, scenario.duration + 1.0);
    std::this_thread::sleep_for(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::duration<double>{run_seconds}));
    stop.store(true, std::memory_order_release);
    for (auto& thread : threads)
        thread.join();
    model.stop();
}


struct Topic_stats
{
    std::string topic;
    std::uint64_t count = 0;
    std::vector<std::uint64_t> timestamps;
    std::vector<std::uint64_t> publish_times;
    std::vector<std::uint64_t> latency_ns;
    std::uint64_t start_ns = 0;
};

std::uint64_t sensor_timestamp_ns(const std::string& topic,
                                  const void* payload, std::size_t size,
                                  std::uint64_t publish_time_ns)
{
    if (topic.rfind("/sensor/camera_", 0) == 0 ||
        topic == "/sensor/lidar") {
        if (size < 12)
            return publish_time_ns;
        std::uint32_t sec = 0;
        std::uint32_t nsec = 0;
        std::memcpy(&sec, static_cast<const std::uint8_t*>(payload) + 4,
                    sizeof sec);
        std::memcpy(&nsec, static_cast<const std::uint8_t*>(payload) + 8,
                    sizeof nsec);
        return static_cast<std::uint64_t>(sec) * 1000000000ULL + nsec;
    }
    try {
        const auto text =
            std::string{static_cast<const char*>(payload), size};
        const auto json = nlohmann::json::parse(text);
        if (json.contains("timestamp")) {
            const auto& timestamp = json["timestamp"];
            return timestamp.value("sec", 0ULL) * 1000000000ULL +
                   timestamp.value("nsec", 0ULL);
        }
    } catch (const std::exception&) {
    }
    return publish_time_ns;
}

void run_subscriber_topic(exec::Subscriber& subscriber, Topic_stats& stats,
                          const std::atomic<bool>& stop,
                          std::uint64_t attach_ns)
{
    auto* reader = subscriber.make_reader();
    if (!reader) {
        std::fprintf(stderr, "subscriber reader failed: %s\n",
                     stats.topic.c_str());
        return;
    }
    subscriber.skip_to_latest();
    stats.start_ns = now_ns();
    while (!stop.load(std::memory_order_acquire)) {
        while (reader->try_read()) {
            const auto publish_time = reader->publish_time_ns();
            if (publish_time < attach_ns)
                continue;
            const auto received = now_ns();
            const auto sensor_time = sensor_timestamp_ns(
                stats.topic, reader->payload(), reader->payload_size(),
                publish_time);
            ++stats.count;
            stats.timestamps.push_back(sensor_time);
            stats.publish_times.push_back(publish_time);
            if (received > publish_time)
                stats.latency_ns.push_back(received - publish_time);
        }
        std::this_thread::sleep_for(100us);
    }
}

std::uint64_t percentile(std::vector<std::uint64_t> values, double ratio)
{
    if (values.empty())
        return 0;
    const auto index = static_cast<std::size_t>(
        std::clamp(ratio, 0.0, 1.0) * (values.size() - 1));
    std::nth_element(values.begin(), values.begin() + index, values.end());
    return values[index];
}

double median_nearest_skew(std::vector<std::uint64_t> left,
                           std::vector<std::uint64_t> right)
{
    if (left.empty() || right.empty())
        return 0.0;
    const auto max_stamp = std::max(left.back(), right.back());
    const auto cutoff = max_stamp > 2000000000ULL
                            ? max_stamp - 2000000000ULL
                            : 0ULL;
    left.erase(std::lower_bound(left.begin(), left.end(), cutoff),
               left.end());
    right.erase(std::lower_bound(right.begin(), right.end(), cutoff),
                right.end());
    if (left.empty() || right.empty())
        return 0.0;

    std::vector<std::uint64_t> differences;
    std::size_t index = 0;
    for (const auto stamp : left) {
        while (index + 1 < right.size() &&
               std::llabs(static_cast<long long>(right[index + 1]) -
                          static_cast<long long>(stamp)) <
                   std::llabs(static_cast<long long>(right[index]) -
                              static_cast<long long>(stamp))) {
            ++index;
        }
        differences.push_back(static_cast<std::uint64_t>(
            std::llabs(static_cast<long long>(right[index]) -
                       static_cast<long long>(stamp))));
    }
    std::sort(differences.begin(), differences.end());
    return static_cast<double>(differences[differences.size() / 2]) / 1e6;
}

struct Trigger_rule
{
    std::string event;
    std::size_t before_sec = 0;
    std::size_t after_sec = 0;
    std::vector<std::string> topics;
};

std::vector<std::string> all_topics()
{
    return kRecordedTopics;
}

const std::vector<Trigger_rule>& trigger_rules(Run_mode mode)
{
    static const std::vector<Trigger_rule> demo_rules = {
        {"camera_occluded", 2, 2, kCameraTopics},
        {"aeb_triggered", 5, 3, all_topics()},
        {"slippery_road", 3, 3, kVehicleTopics},
        {"driver_takeover", 10, 1, all_topics()},
    };
    static const std::vector<Trigger_rule> l3_rules = {
        {"camera_occluded", 2, 2, kL3CameraTopics},
        {"aeb_triggered", 3, 2, kL3RecordedTopics},
        {"slippery_road", 2, 2, kVehicleTopics},
        {"driver_takeover", 3, 1, kL3RecordedTopics},
        {"sensor_degraded", 1, 1, kL3RecordedTopics},
        {"redundancy_switch", 2, 2, kL3RecordedTopics},
    };
    return mode == Run_mode::l3 ? l3_rules : demo_rules;
}

void run_trigger_watcher(exec::Subscriber& event_subscriber,
                         data::Trigger_client& trigger_client,
                         const std::atomic<bool>& stop, Run_mode mode)
{
    auto* reader = event_subscriber.make_reader();
    if (!reader) {
        std::fprintf(stderr, "trigger watcher reader failed\n");
        return;
    }
    // 不 skip_to_latest：允许 processor 晚于 sensor 启动时消费 event ring 中
    // 的积压事件。
    while (!stop.load(std::memory_order_acquire)) {
        while (reader->try_read()) {
            try {
                const auto text = std::string{
                    static_cast<const char*>(reader->payload()),
                    reader->payload_size()};
                const auto json = nlohmann::json::parse(text);
                const auto name = json.value("name", std::string{});
                const auto& timestamp = json["timestamp"];
                const auto stamp_ns =
                    timestamp.value("sec", 0ULL) * 1000000000ULL +
                    timestamp.value("nsec", 0ULL);
                const auto& rules = trigger_rules(mode);
                const auto rule = std::find_if(
                    rules.begin(), rules.end(),
                    [&name](const Trigger_rule& item) {
                        return item.event == name;
                    });
                if (rule == rules.end())
                    continue;
                auto trigger = data::Trigger::make_unique(
                    "event-" + name, "valley-drive",
                    std::chrono::milliseconds{stamp_ns / 1000000ULL},
                    rule->before_sec, rule->after_sec);
                trigger->description = "driving event " + name;
                trigger->topic = rule->topics;
                if (trigger_client.send(*trigger)) {
                    std::printf("trigger sent: %s\n", name.c_str());
                } else {
                    std::fprintf(stderr, "trigger send failed: %s: %s\n",
                                 name.c_str(), trigger_client.error().c_str());
                }
            } catch (const std::exception&) {
            }
        }
        std::this_thread::sleep_for(20ms);
    }
}

void run_processor(const Options& options)
{
    const Run_mode mode =
        options.mode == "l3" ? Run_mode::l3 : Run_mode::demo;
    const auto& topics = topics_for(mode);
    const auto attach_ns = now_ns();
    std::vector<std::unique_ptr<exec::Subscriber>> subscribers;
    std::vector<Topic_stats> stats(topics.size());
    std::atomic<bool> stop{false};

    for (std::size_t i = 0; i < topics.size(); ++i) {
        auto subscriber = exec::acquire_subscriber(topics[i], "realtime");
        if (!subscriber) {
            std::fprintf(stderr, "subscriber attach failed: %s\n",
                         topics[i].c_str());
            return;
        }
        stats[i].topic = topics[i];
        subscribers.push_back(std::move(subscriber));
    }

    auto event_subscriber =
        exec::acquire_subscriber("/event/driving_event", "event_watcher");
    data::Trigger_client::Options trigger_options;
    trigger_options.address = options.trigger_address;
    trigger_options.connect_timeout = 2000ms;
    trigger_options.request_timeout = 2000ms;
    // Trigger_client::send() 会在未连接时自动 connect；不在启动时强依赖
    // recorder 已就绪。
    data::Trigger_client trigger_client{trigger_options};

    std::vector<std::thread> threads;
    for (std::size_t i = 0; i < subscribers.size(); ++i) {
        threads.emplace_back([&, i] {
            run_subscriber_topic(*subscribers[i], stats[i], stop,
                                 attach_ns);
        });
    }
    std::thread trigger_thread;
    if (event_subscriber) {
        trigger_thread = std::thread([&] {
            run_trigger_watcher(*event_subscriber, trigger_client, stop,
                                mode);
        });
    }

    const double run_seconds =
        std::max<double>(options.duration_sec + 1.0, 31.0);
    std::this_thread::sleep_for(
        std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::duration<double>{run_seconds}));
    stop.store(true, std::memory_order_release);
    for (auto& thread : threads)
        thread.join();
    if (trigger_thread.joinable())
        trigger_thread.join();

    for (auto& item : stats) {
        std::sort(item.timestamps.begin(), item.timestamps.end());
        std::sort(item.publish_times.begin(), item.publish_times.end());
        double hz = 0.0;
        if (item.publish_times.size() > 1) {
            const auto span_ns =
                item.publish_times.back() - item.publish_times.front();
            if (span_ns > 0)
                hz = static_cast<double>(item.publish_times.size() - 1) *
                     1e9 / static_cast<double>(span_ns);
        }
        std::sort(item.latency_ns.begin(), item.latency_ns.end());
        std::printf(
            "subscriber %s hz=%.2f count=%llu p50=%.3fms p99=%.3fms\n",
            item.topic.c_str(), hz,
            static_cast<unsigned long long>(item.count),
            static_cast<double>(percentile(item.latency_ns, 0.50)) / 1e6,
            static_cast<double>(percentile(item.latency_ns, 0.99)) / 1e6);
    }

    const auto front_index = topic_index(
        topics, mode == Run_mode::l3 ? "/sensor/camera_front_center"
                                     : "/sensor/camera_front");
    const auto imu_index = topic_index(topics, "/sensor/imu");
    const auto lidar_index = topic_index(
        topics, mode == Run_mode::l3 ? "/sensor/lidar_front_roof"
                                     : "/sensor/lidar");
    if (front_index < stats.size() && imu_index < stats.size() &&
        lidar_index < stats.size()) {
        const auto& front = stats[front_index];
        const auto& imu = stats[imu_index];
        const auto& lidar = stats[lidar_index];
        std::printf(
            "skew cam-imu=%.3fms lidar-imu=%.3fms cam-lidar=%.3fms\n",
            median_nearest_skew(front.timestamps, imu.timestamps),
            median_nearest_skew(lidar.timestamps, imu.timestamps),
            median_nearest_skew(front.timestamps, lidar.timestamps));
    }
}

void run_recorder(const Options& options)
{
    const Run_mode mode =
        options.mode == "l3" ? Run_mode::l3 : Run_mode::demo;
    const Run_profile profile = profile_for(mode);
    const auto& recorded = *profile.recorded;
    data::Recorder_config config;
    config.name = "valley-drive";

    std::vector<data::Bundle_config> bundles;
    if (mode == Run_mode::l3) {
        data::Bundle_config camera_bundle;
        camera_bundle.name = "camera";
        camera_bundle.topics = kL3CameraTopics;
        camera_bundle.max_file_size = 512 * 1024 * 1024;
        camera_bundle.max_queue_bytes = 512 * 1024 * 1024;
        camera_bundle.write_mode = data::Write_mode::ASYNC;
        camera_bundle.thread_lane = "camera";
        bundles.push_back(camera_bundle);

        data::Bundle_config lidar_bundle;
        lidar_bundle.name = "lidar";
        lidar_bundle.topics = kL3LidarTopics;
        lidar_bundle.max_file_size = 128 * 1024 * 1024;
        lidar_bundle.max_queue_bytes = 64 * 1024 * 1024;
        lidar_bundle.write_mode = data::Write_mode::ASYNC;
        lidar_bundle.thread_lane = "lidar";
        bundles.push_back(lidar_bundle);

        data::Bundle_config radar_bundle;
        radar_bundle.name = "radar";
        radar_bundle.topics = kL3RadarTopics;
        radar_bundle.max_file_size = 64 * 1024 * 1024;
        radar_bundle.max_queue_bytes = 32 * 1024 * 1024;
        radar_bundle.write_mode = data::Write_mode::ASYNC;
        radar_bundle.thread_lane = "radar";
        bundles.push_back(radar_bundle);

        data::Bundle_config vehicle_bundle;
        vehicle_bundle.name = "vehicle";
        vehicle_bundle.topics = kVehicleTopics;
        vehicle_bundle.max_file_size = 128 * 1024 * 1024;
        vehicle_bundle.max_queue_bytes = 64 * 1024 * 1024;
        vehicle_bundle.write_mode = data::Write_mode::ASYNC;
        vehicle_bundle.thread_lane = "vehicle";
        bundles.push_back(vehicle_bundle);
    } else {
        data::Bundle_config camera_bundle;
        camera_bundle.name = "camera";
        camera_bundle.topics = kCameraTopics;
        camera_bundle.max_file_size = 256 * 1024 * 1024;
        camera_bundle.max_queue_bytes = 256 * 1024 * 1024;
        camera_bundle.write_mode = data::Write_mode::ASYNC;
        camera_bundle.thread_lane = "camera";
        bundles.push_back(camera_bundle);

        data::Bundle_config lidar_bundle;
        lidar_bundle.name = "lidar";
        lidar_bundle.topics = {"/sensor/lidar"};
        lidar_bundle.max_file_size = 64 * 1024 * 1024;
        lidar_bundle.max_queue_bytes = 64 * 1024 * 1024;
        lidar_bundle.write_mode = data::Write_mode::ASYNC;
        lidar_bundle.thread_lane = "sensors";
        bundles.push_back(lidar_bundle);

        data::Bundle_config vehicle_bundle;
        vehicle_bundle.name = "vehicle";
        vehicle_bundle.topics = kVehicleTopics;
        vehicle_bundle.max_file_size = 128 * 1024 * 1024;
        vehicle_bundle.max_queue_bytes = 128 * 1024 * 1024;
        vehicle_bundle.write_mode = data::Write_mode::ASYNC;
        vehicle_bundle.thread_lane = "sensors";
        bundles.push_back(vehicle_bundle);
    }
    config.bundles = std::move(bundles);

    data::Recorder_options recorder_options;
    recorder_options.storage_directory = options.storage;
    recorder_options.poll_interval = 20ms;
    recorder_options.sync_on_close = true;
    recorder_options.sync_interval_ms = 0;
    recorder_options.sync_interval_bytes = 0;
    recorder_options.check_incomplete_mcap = true;
    recorder_options.on_incomplete_mcap = [](const std::string& path) {
        std::fprintf(stderr, "incomplete MCAP: %s\n", path.c_str());
    };
    recorder_options.on_trigger_done = [](const data::Trigger& trigger) {
        std::printf(
            "trigger done: %s status=%s topics=%zu manifest=%s files=%zu\n",
            trigger.name.c_str(), trigger.status.c_str(),
            trigger.topic.size(), trigger.manifest_file.c_str(),
            trigger.files.size());
    };

    auto recorder = data::Recorder::create(config, recorder_options);
    if (!recorder) {
        std::fprintf(stderr, "recorder create failed\n");
        return;
    }

    std::vector<std::unique_ptr<exec::Subscriber>> subscribers;
    for (const auto& topic : recorded) {
        auto subscriber = exec::acquire_subscriber(topic, "recorder");
        if (!subscriber) {
            std::fprintf(stderr, "recorder attach failed: %s\n",
                         topic.c_str());
            return;
        }
        const auto schema = schema_for(topic);
        data::Topic recorder_topic;
        recorder_topic.name = topic;
        recorder_topic.channel = subscriber->channel();
        recorder_topic.schema_name = schema.name;
        recorder_topic.schema_encoding = schema.encoding;
        recorder_topic.schema_data = schema.data;
        recorder_topic.message_encoding = schema.message_encoding;
        if (!recorder.add_topic(recorder_topic)) {
            std::fprintf(stderr, "recorder add_topic failed: %s\n",
                         topic.c_str());
            return;
        }
        subscribers.push_back(std::move(subscriber));
    }

    recorder.start();
    std::atomic<bool> recording_running{true};
    std::atomic<unsigned> fired{0};

    // Trigger_sink 使用 main 线程驱动的前台 event loop，不再创建 sink 线程。
    serve::Event_loop sink_loop{"recorder-trigger-sink",
                                serve::Event_loop::Mode::FOREGROUND};
    data::Trigger_sink::Options sink_options;
    sink_options.address = options.trigger_address;
    data::Trigger_sink trigger_sink{
        sink_options, [&](data::Trigger::Ptr trigger) {
            const std::string name = trigger->name;
            const bool accepted = recorder.record(std::move(trigger));
            if (accepted) {
                ++fired;
                std::printf("trigger accepted: %s\n", name.c_str());
            } else {
                std::fprintf(stderr, "trigger rejected: %s\n", name.c_str());
            }
            return accepted;
        }};
    if constexpr (Has_external_loop_start<
                      data::Trigger_sink, serve::Event_loop>::value) {
        if (!trigger_sink.start(sink_loop)) {
            std::fprintf(stderr, "trigger sink start failed: %s: %s\n",
                         options.trigger_address.c_str(),
                         trigger_sink.error().c_str());
            recorder.stop();
            return;
        }
    } else {
        if (!trigger_sink.start()) {
            std::fprintf(stderr, "trigger sink start failed: %s: %s\n",
                         options.trigger_address.c_str(),
                         trigger_sink.error().c_str());
            recorder.stop();
            return;
        }
    }
    std::printf("trigger sink: %s\n", trigger_sink.address().c_str());

#if VALLEY_DRIVE_HAVE_RECORDER_CONTROL
    std::unique_ptr<data::Recorder_control_server> control_server;
    if (!options.control_address.empty()) {
        data::Recorder_control_server::Handlers handlers;
        handlers.list = [&] {
            data::Recorder_control_status status;
            status.name = config.name;
            status.running = recording_running.load(std::memory_order_acquire);
            status.failed = recorder.failed();
            status.error = recorder.error();
            status.metrics = recorder.metrics();
            std::vector<data::Recorder_control_status> statuses;
            statuses.push_back(std::move(status));
            return statuses;
        };
        handlers.start = [&](const std::string& name, std::string& error) {
            if (name != config.name) {
                error = "unknown recorder: " + name;
                return false;
            }
            if (recording_running.load(std::memory_order_acquire))
                return true;
            recorder.start();
            if (recorder.failed()) {
                error = recorder.error();
                return false;
            }
            recording_running.store(true, std::memory_order_release);
            return true;
        };
        handlers.stop = [&](const std::string& name, std::string& error) {
            if (name != config.name) {
                error = "unknown recorder: " + name;
                return false;
            }
            if (!recording_running.exchange(false,
                                             std::memory_order_acq_rel))
                return true;
            recorder.stop();
            if (recorder.failed()) {
                error = recorder.error();
                return false;
            }
            return true;
        };
        data::Recorder_control_server::Options control_options;
        control_options.address = options.control_address;
        control_server = std::make_unique<data::Recorder_control_server>(
            std::move(control_options), std::move(handlers));
        if (!control_server->start(sink_loop)) {
            std::fprintf(stderr,
                         "recorder control start failed: %s: %s\n",
                         options.control_address.c_str(),
                         control_server->error().c_str());
            control_server.reset();
        } else {
            std::printf("recorder control: %s\n",
                        control_server->address().c_str());
        }
    }
#endif

    const double run_seconds =
        std::max<double>(options.duration_sec + 2.0, 32.0);
    const auto deadline =
        std::chrono::steady_clock::now() +
        std::chrono::duration_cast<std::chrono::steady_clock::duration>(
            std::chrono::duration<double>{run_seconds});
    if constexpr (Has_external_loop_start<
                      data::Trigger_sink, serve::Event_loop>::value) {
        while (std::chrono::steady_clock::now() < deadline)
            (void)sink_loop.run_for(std::chrono::milliseconds{50});
    } else {
        std::this_thread::sleep_until(deadline);
    }

#if VALLEY_DRIVE_HAVE_RECORDER_CONTROL
    if (control_server)
        control_server->stop();
#endif
    trigger_sink.stop();
    if constexpr (Has_external_loop_start<
                      data::Trigger_sink, serve::Event_loop>::value) {
        sink_loop.stop();
    }
    recorder.stop();

    std::printf("recorder incomplete_mcap=%zu\n",
                recorder.incomplete_mcap_count());
    std::printf("recorder fired=%u\n", fired.load());
    for (const auto& metrics : recorder.metrics()) {
        std::printf(
            "recorder %s/%s mode=%s written=%llu dropped=%llu "
            "segments=%llu pre_roll_truncated=%llu late=%llu\n",
            config.name.c_str(), metrics.name.c_str(),
            metrics.mode == data::Write_mode::ASYNC ? "async" : "sync",
            static_cast<unsigned long long>(metrics.written),
            static_cast<unsigned long long>(metrics.dropped),
            static_cast<unsigned long long>(metrics.segment_count),
            static_cast<unsigned long long>(metrics.pre_roll_truncated),
            static_cast<unsigned long long>(metrics.late_triggers));
    }
}

class Process_heartbeat
{
public:
    explicit Process_heartbeat(const char* name)
    {
        const auto period = std::chrono::milliseconds{500};
        const auto deadline = std::chrono::milliseconds{450};
        auto stats = exec::acquire_periodic_stats(name, period, deadline);
        if (!stats)
            std::fprintf(stderr, "heartbeat: cannot claim %s\n", name);
        exec::Cyclic_task::Config config;
        config.name = name;
        config.period = period;
        config.deadline = deadline;
        config.stats_writer = std::move(stats);
        task_ = std::make_unique<exec::Cyclic_task>(
            std::move(config), [] {});
        thread_ = std::thread([this] { task_->run(); });
    }

    ~Process_heartbeat()
    {
        task_->stop();
        if (thread_.joinable())
            thread_.join();
    }

    Process_heartbeat(const Process_heartbeat&) = delete;
    Process_heartbeat& operator=(const Process_heartbeat&) = delete;

private:
    std::unique_ptr<exec::Cyclic_task> task_;
    std::thread thread_;
};

void run_broker(const Options& options)
{
    struct Task_spec
    {
        const char* name;
        std::chrono::milliseconds period;
        std::chrono::milliseconds deadline;
    };
    const Task_spec specs[] = {
        {"main_loop", std::chrono::milliseconds{20}, std::chrono::milliseconds{15}},
        {"health_check", std::chrono::milliseconds{1000}, std::chrono::milliseconds{900}},
        {"metrics_flush", std::chrono::milliseconds{500}, std::chrono::milliseconds{450}},
        {"watchdog", std::chrono::milliseconds{100}, std::chrono::milliseconds{90}},
    };

    std::vector<std::unique_ptr<exec::Cyclic_task>> tasks;
    std::vector<std::thread> threads;
    tasks.reserve(std::size(specs));
    threads.reserve(std::size(specs));
    for (const auto& spec : specs) {
        auto stats = exec::acquire_periodic_stats(spec.name, spec.period,
                                                  spec.deadline);
        if (!stats)
            std::fprintf(stderr, "broker: cannot claim %s\n", spec.name);
        exec::Cyclic_task::Config config;
        config.name = spec.name;
        config.period = spec.period;
        config.deadline = spec.deadline;
        config.stats_writer = std::move(stats);
        auto task = std::make_unique<exec::Cyclic_task>(
            std::move(config), [] {});
        exec::Cyclic_task* task_ptr = task.get();
        tasks.push_back(std::move(task));
        threads.emplace_back([task_ptr] { task_ptr->run(); });
    }

    std::this_thread::sleep_for(
        std::chrono::seconds{std::max(1, options.duration_sec)});
    for (auto& task : tasks)
        task->stop();
    for (auto& thread : threads)
        thread.join();
}

}  // namespace

int main(int argc, char** argv)
{
    const Options options = parse_args(argc, argv);
    if (options.mode != "demo" && options.mode != "l3") {
        std::fprintf(stderr, "unknown mode: %s\n", options.mode.c_str());
        return 2;
    }
    if (options.role != "broker" && options.role != "sensor" &&
        options.role != "processor" && options.role != "recorder") {
        std::fprintf(stderr, "unknown role: %s\n", options.role.c_str());
        return 2;
    }

    exec::Initializer_options initializer;
    initializer.mode = exec::Model::BROKER;
    initializer.application = options.application;
    initializer.socket_dir = options.socket_dir;
    if (options.role == "processor")
        initializer.client_name = "processor";
    else if (options.role == "recorder")
        initializer.client_name = "recorder";
    else if (options.role == "broker")
        initializer.client_name = "broker";
    else
        initializer.client_name = "sensor";
    if (!exec::initialize(initializer)) {
        std::fprintf(stderr,
                     "exec initialize failed: application=%s socket_dir=%s\n",
                     options.application.c_str(), options.socket_dir.c_str());
        return 1;
    }

    std::unique_ptr<Process_heartbeat> heartbeat;
    if (options.role != "broker")
        heartbeat = std::make_unique<Process_heartbeat>("process_heartbeat");

    if (options.role == "sensor")
        run_sensor(options);
    else if (options.role == "processor")
        run_processor(options);
    else if (options.role == "broker")
        run_broker(options);
    else
        run_recorder(options);
    heartbeat.reset();
#if VALLEY_DRIVE_HAVE_RECORDER_CONTROL
    exec::shutdown();
#endif
    return 0;
}
