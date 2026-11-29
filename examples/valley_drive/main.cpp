// Copyright (c) 2026 shangu.
// Developed with DSH (DeepSeek Harness).

#include "data/recorder.h"
#include "data/recorder_config.h"
#include "data/trigger.h"
#include "exec/broker/broker.h"
#include "serve/address.h"

#include "common/foxglove_json.h"
#include "common/foxglove_messages.h"
#include "sensor/camera_device.h"
#include "sensor/imu_device.h"
#include "sensor/lidar_device.h"

#include "foxglove_schemas.h"

#ifdef VALLEY_DRIVE_HAVE_FOXGLOVE_MESSAGES
#include <foxglove/schemas/ros2/LaserScan.hpp>
#include <foxglove/schemas/ros2/RawImage.hpp>
#endif

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

namespace {

constexpr std::size_t CAMERA_WIDTH = 640;
constexpr std::size_t CAMERA_HEIGHT = 480;

const std::vector<std::string> TOPICS = {
    "/sensor/camera_front", "/sensor/camera_near",
    "/sensor/camera_left",  "/sensor/camera_right",
    "/sensor/imu",          "/sensor/lidar",
};

std::uint64_t now_ns()
{
    return static_cast<std::uint64_t>(
        std::chrono::duration_cast<std::chrono::nanoseconds>(
            std::chrono::system_clock::now().time_since_epoch())
            .count());
}

std::int64_t now_ms()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch())
        .count();
}

std::string default_application()
{
    return "valley-drive";
}

void usage(const char* exe)
{
    std::printf(
        "usage: %s <publisher|subscriber|recorder> [options]\n"
        "  --application NAME   supervisor application (default valley-drive)\n"
        "  --socket-dir DIR     POSIX supervisor socket directory (default /tmp)\n"
        "  --duration N         run seconds (default 30)\n"
        "  --trigger-after N    recorder trigger base delay (default 5)\n"
        "  --storage DIR        recorder output directory\n",
        exe);
}

struct Options
{
    std::string role;
    std::string application = default_application();
    std::string socket_dir = "/tmp";
    std::string storage = ".";
    int duration_sec = 30;
    int trigger_after_sec = 5;
};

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
        else if (arg == "--trigger-after")
            options.trigger_after_sec = std::stoi(value("--trigger-after"));
        else if (arg == "--storage")
            options.storage = value("--storage");
        else if (arg == "--help" || arg == "-h") {
            usage(argv[0]);
            std::exit(0);
        } else {
            std::fprintf(stderr, "unknown arg: %s\n", arg.c_str());
            std::exit(2);
        }
    }
    return options;
}

bool publish_json(exec::broker::Publisher& publisher,
                  const nlohmann::json& message)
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

template <typename Message>
bool publish_encoded(exec::broker::Publisher& publisher, const Message& message)
{
    std::size_t required = 0;
    (void)message.encode(nullptr, 0, &required);
    if (required == 0)
        return false;

    auto chunk = publisher.acquire_chunk();
    if (!chunk || required > chunk->capacity())
        return false;

    std::size_t written = 0;
    if (!message.encode(static_cast<std::uint8_t*>(chunk->data()),
                        chunk->capacity(), &written) ||
        written > chunk->capacity()) {
        return false;
    }
    chunk->set_size(written);
    chunk->set_publish_time_ns(now_ns());
    return publisher.publish(std::move(*chunk));
}

#endif

void run_publisher(exec::broker::Broker& broker, const Options& options)
{
    auto camera_front = broker.acquire_publisher("/sensor/camera_front");
    auto camera_near = broker.acquire_publisher("/sensor/camera_near");
    auto camera_left = broker.acquire_publisher("/sensor/camera_left");
    auto camera_right = broker.acquire_publisher("/sensor/camera_right");
    auto imu = broker.acquire_publisher("/sensor/imu");
    auto lidar = broker.acquire_publisher("/sensor/lidar");
    if (!camera_front || !camera_near || !camera_left || !camera_right ||
        !imu || !lidar) {
        std::fprintf(stderr, "publisher attach failed\n");
        return;
    }

    sensor_sim::CameraDevice camera_front_device("camera front",
                                                 "/sensor/camera_front");
    sensor_sim::CameraDevice camera_near_device("camera near",
                                                "/sensor/camera_near");
    sensor_sim::CameraDevice camera_left_device("camera left",
                                                "/sensor/camera_left");
    sensor_sim::CameraDevice camera_right_device("camera right",
                                                 "/sensor/camera_right");
    for (auto* device : {&camera_front_device, &camera_near_device,
                         &camera_left_device, &camera_right_device}) {
        device->set_image_size(static_cast<std::uint32_t>(CAMERA_WIDTH),
                               static_cast<std::uint32_t>(CAMERA_HEIGHT));
        device->set_encoding("rgb8");
    }
    camera_front_device.set_data_callback(
        [&](const foxglove::RawImage& image, std::uint32_t) {
#ifdef VALLEY_DRIVE_HAVE_FOXGLOVE_MESSAGES
            (void)publish_encoded(*camera_front, to_ros2(image));
#else
            (void)publish_json(*camera_front, foxglove::to_json(image));
#endif
        });
    camera_near_device.set_data_callback(
        [&](const foxglove::RawImage& image, std::uint32_t) {
#ifdef VALLEY_DRIVE_HAVE_FOXGLOVE_MESSAGES
            (void)publish_encoded(*camera_near, to_ros2(image));
#else
            (void)publish_json(*camera_near, foxglove::to_json(image));
#endif
        });
    camera_left_device.set_data_callback(
        [&](const foxglove::RawImage& image, std::uint32_t) {
#ifdef VALLEY_DRIVE_HAVE_FOXGLOVE_MESSAGES
            (void)publish_encoded(*camera_left, to_ros2(image));
#else
            (void)publish_json(*camera_left, foxglove::to_json(image));
#endif
        });
    camera_right_device.set_data_callback(
        [&](const foxglove::RawImage& image, std::uint32_t) {
#ifdef VALLEY_DRIVE_HAVE_FOXGLOVE_MESSAGES
            (void)publish_encoded(*camera_right, to_ros2(image));
#else
            (void)publish_json(*camera_right, foxglove::to_json(image));
#endif
        });

    sensor_sim::ImuDevice imu_device("imu", "/sensor/imu");
    imu_device.set_data_callback(
        [&](const foxglove::Imu& data, std::uint32_t) {
            (void)publish_json(*imu, foxglove::to_json(data));
        });

    sensor_sim::LidarDevice lidar_device("lidar", "/sensor/lidar");
    lidar_device.set_data_callback(
        [&](const foxglove::LaserScan& scan, std::uint32_t) {
#ifdef VALLEY_DRIVE_HAVE_FOXGLOVE_MESSAGES
            (void)publish_encoded(*lidar, to_ros2(scan));
#else
            (void)publish_json(*lidar, foxglove::to_json(scan));
#endif
        });

    camera_front_device.start(10);
    camera_near_device.start(10);
    camera_left_device.start(10);
    camera_right_device.start(10);
    imu_device.start(100);
    lidar_device.start(10);
    std::this_thread::sleep_for(std::chrono::seconds(options.duration_sec));
    camera_front_device.stop();
    camera_near_device.stop();
    camera_left_device.stop();
    camera_right_device.stop();
    imu_device.stop();
    lidar_device.stop();
}

void run_subscriber(exec::broker::Broker& broker, const Options& options)
{
    std::vector<std::shared_ptr<exec::broker::Subscriber>> subscribers;
    std::vector<std::atomic<std::uint64_t>> counts(TOPICS.size());
    for (std::size_t i = 0; i < TOPICS.size(); ++i) {
        auto subscriber = broker.acquire_subscriber(TOPICS[i]);
        if (!subscriber) {
            std::fprintf(stderr, "subscriber attach failed: %s\n",
                         TOPICS[i].c_str());
            return;
        }
        subscriber->set_handler(
            [&counts, i](const exec::broker::Message_view& message) {
                (void)message;
                counts[i].fetch_add(1, std::memory_order_relaxed);
            });
        subscriber->start();
        subscribers.push_back(std::move(subscriber));
    }

    std::this_thread::sleep_for(std::chrono::seconds(options.duration_sec));
    for (auto& subscriber : subscribers)
        subscriber->stop();
    for (std::size_t i = 0; i < TOPICS.size(); ++i)
        std::printf("subscriber %s received=%llu\n", TOPICS[i].c_str(),
                    static_cast<unsigned long long>(
                        counts[i].load(std::memory_order_relaxed)));
}

void run_recorder(exec::broker::Broker& broker, const Options& options)
{
    struct Topic_schema
    {
        std::string name;
        std::string encoding;
        std::string data;
        std::string message_encoding;
    };

    const auto schema_for = [](const std::string& topic) -> Topic_schema {
        if (topic.rfind("/sensor/camera_", 0) == 0) {
#ifdef VALLEY_DRIVE_HAVE_FOXGLOVE_MESSAGES
            const auto schema = foxglove::schemas::ros2::RawImage::schema();
            return {std::string{schema.name}, std::string{schema.encoding},
                    std::string{reinterpret_cast<const char*>(schema.data),
                                schema.data_len},
                    std::string{
                        foxglove::schemas::ros2::RawImage::message_encoding()}};
#else
            return {"foxglove.RawImage", "jsonschema",
                    std::string{foxglove_schemas::raw_image}, "json"};
#endif
        }
        if (topic == "/sensor/imu")
            return {"foxglove.Imu", "jsonschema",
                    std::string{foxglove_schemas::imu}, "json"};
        if (topic == "/sensor/lidar") {
#ifdef VALLEY_DRIVE_HAVE_FOXGLOVE_MESSAGES
            const auto schema = foxglove::schemas::ros2::LaserScan::schema();
            return {std::string{schema.name}, std::string{schema.encoding},
                    std::string{reinterpret_cast<const char*>(schema.data),
                                schema.data_len},
                    std::string{
                        foxglove::schemas::ros2::LaserScan::message_encoding()}};
#else
            return {"foxglove.LaserScan", "jsonschema",
                    std::string{foxglove_schemas::laser_scan}, "json"};
#endif
        }
        return {};
    };

    data::Recorder_config config;
    config.name = "valley-drive";

    // 两个 bundle 各自独立写 MCAP；topic 在 bundle 之间不能重复。
    // camera bundle 负责 4 路相机，sensor bundle 负责 IMU / LiDAR。
    data::Bundle_config camera_bundle;
    camera_bundle.name = "camera";
    camera_bundle.topics = {
        "/sensor/camera_front",
        "/sensor/camera_near",
        "/sensor/camera_left",
        "/sensor/camera_right",
    };
    camera_bundle.max_file_size = 50 * 1024 * 1024;
    camera_bundle.write_mode = data::Write_mode::ASYNC;
    camera_bundle.max_queue_bytes = 256 * 1024 * 1024;

    data::Bundle_config sensor_bundle;
    sensor_bundle.name = "sensor";
    sensor_bundle.topics = {"/sensor/imu", "/sensor/lidar"};
    sensor_bundle.max_file_size = 50 * 1024 * 1024;
    sensor_bundle.write_mode = data::Write_mode::ASYNC;
    sensor_bundle.max_queue_bytes = 256 * 1024 * 1024;

    config.bundles = {camera_bundle, sensor_bundle};

    data::Recorder_options recorder_options;
    recorder_options.storage_directory = options.storage;
    recorder_options.poll_interval = std::chrono::milliseconds{20};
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

    for (const auto& topic : TOPICS) {
        auto subscriber = broker.acquire_subscriber_for_pull(topic);
        if (!subscriber) {
            std::fprintf(stderr, "recorder pull attach failed: %s\n",
                         topic.c_str());
            return;
        }
        data::Subscriber_topic subscriber_topic;
        subscriber_topic.name = topic;
        subscriber_topic.subscriber = std::move(subscriber);
        const auto schema = schema_for(topic);
        subscriber_topic.schema_name = schema.name;
        subscriber_topic.schema_encoding = schema.encoding;
        subscriber_topic.schema_data = schema.data;
        subscriber_topic.message_encoding = schema.message_encoding;
        if (!recorder.add_topic(std::move(subscriber_topic))) {
            std::fprintf(stderr, "recorder add_topic failed: %s\n",
                         topic.c_str());
            return;
        }
    }

    recorder.start();

    // 演示多个随机 trigger：
    //   - trigger 时间落在一个 1s 的窗口内，前后窗口互相重叠；
    //   - 每个 trigger 都包含 imu / camera_front，再随机附带其它 topic。
    constexpr int TRIGGER_COUNT = 4;
    std::random_device device;
    const auto seed = static_cast<std::uint32_t>(
        device() ^ static_cast<std::uint32_t>(now_ms()));
    std::mt19937 generator{seed};
    std::printf("recorder trigger seed=%u count=%d\n", seed, TRIGGER_COUNT);

    const int base_sec =
        std::max(1, std::min(options.trigger_after_sec,
                             options.duration_sec - 5));
    const std::int64_t base_ms =
        now_ms() + static_cast<std::int64_t>(base_sec) * 1000;

    std::uniform_int_distribution<int> offset_dist{0, 1000};
    std::vector<int> offsets;
    offsets.reserve(TRIGGER_COUNT);
    for (int i = 0; i < TRIGGER_COUNT; ++i)
        offsets.push_back(offset_dist(generator));
    std::sort(offsets.begin(), offsets.end());

    std::uniform_int_distribution<int> window_dist{2, 3};
    std::vector<std::string> topics{"/sensor/imu", "/sensor/camera_front"};
    std::vector<std::string> extras;
    for (const auto& topic : TOPICS) {
        if (topic != "/sensor/imu" && topic != "/sensor/camera_front")
            extras.push_back(topic);
    }

    for (int i = 0; i < TRIGGER_COUNT; ++i) {
        std::shuffle(extras.begin(), extras.end(), generator);
        const std::size_t extra_count =
            std::uniform_int_distribution<std::size_t>{0, extras.size()}(
                generator);

        topics = {"/sensor/imu", "/sensor/camera_front"};
        for (std::size_t n = 0; n < extra_count; ++n)
            topics.push_back(extras[n]);
        std::sort(topics.begin(), topics.end());

        const int before = window_dist(generator);
        const int after = window_dist(generator);
        const std::int64_t trigger_ms = base_ms + offsets[i];
        const auto relative_ms =
            static_cast<long long>(base_sec) * 1000 + offsets[i];

        auto trigger = data::Trigger::make_unique(
            "drive-trigger-" + std::to_string(i + 1), "valley-drive",
            std::chrono::milliseconds{trigger_ms},
            static_cast<std::size_t>(before),
            static_cast<std::size_t>(after));
        trigger->description = "random overlapping trigger";
        trigger->topic = topics;

        std::printf(
            "trigger %d/%d at +%lldms before=%ds after=%ds topics=%zu\n",
            i + 1, TRIGGER_COUNT, relative_ms, before, after,
            trigger->topic.size());
        if (!recorder.record(std::move(trigger)))
            std::fprintf(stderr, "trigger %d rejected\n", i + 1);
    }

    std::this_thread::sleep_for(std::chrono::seconds(options.duration_sec));
    recorder.stop();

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

}  // namespace

int main(int argc, char** argv)
{
    const Options options = parse_args(argc, argv);
    if (options.role != "publisher" && options.role != "subscriber" &&
        options.role != "recorder") {
        std::fprintf(stderr, "unknown role: %s\n", options.role.c_str());
        return 2;
    }
    if (options.application.empty()) {
        std::fprintf(stderr, "application must not be empty\n");
        return 2;
    }

    exec::broker::Broker_options broker_options;
    broker_options.client_name = options.role == "subscriber"
                                     ? "realtime"
                                     : (options.role == "recorder" ? "recorder"
                                                                   : "publisher");
    // 和 supervisor 一样：地址由 application 决定。
    const std::string address = serve::Address::make_ipc_address(
        options.application, options.socket_dir);
    broker_options.addresses = {address};
    auto& broker = exec::broker::Broker::instance();
    if (!broker.start(broker_options)) {
        std::fprintf(stderr,
                     "broker start failed: application=%s socket_dir=%s "
                     "address=%s\n",
                     options.application.c_str(), options.socket_dir.c_str(),
                     address.c_str());
        return 1;
    }

    if (options.role == "publisher")
        run_publisher(broker, options);
    else if (options.role == "subscriber")
        run_subscriber(broker, options);
    else
        run_recorder(broker, options);

    broker.stop();
    return 0;
}
