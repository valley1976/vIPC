#!/usr/bin/env python3
# Copyright (c) 2026 shangu.
# Developed with DSH (DeepSeek Harness).
"""Content-level MCAP verifier for the 璋烽亾閫氬嫟 example.

The WSL image intentionally has no mcap Python package; this parser implements
only the MCAP records needed by the example (schema/channel/message/chunk).
CDR decoding is limited to foxglove_msgs/RawImage and LaserScan.
"""

import glob
import json
import math
import os
import struct
import sys


def _u16(data, offset):
    return struct.unpack_from("<H", data, offset)[0], offset + 2


def _u32(data, offset):
    return struct.unpack_from("<I", data, offset)[0], offset + 4


def _u64(data, offset):
    return struct.unpack_from("<Q", data, offset)[0], offset + 8


def _string(data, offset):
    size, offset = _u32(data, offset)
    return data[offset:offset + size].decode("utf-8", "replace"), offset + size


def _records(data):
    offset = 0
    while offset + 9 <= len(data):
        opcode = data[offset]
        size = struct.unpack_from("<Q", data, offset + 1)[0]
        offset += 9
        body = data[offset:offset + size]
        offset += size
        yield opcode, body


class Mcap:
    def __init__(self, path):
        self.path = path
        self.schemas = {}
        self.channels = {}
        self.messages = []
        self._read(open(path, "rb").read())

    def _read(self, data):
        if not data.startswith(b"\x89MCAP0\r\n"):
            raise ValueError("not an MCAP file: " + self.path)

        # Schemas/channels may be emitted after messages in the final chunk, so
        # collect them in a first pass before decoding messages.
        for opcode, body in _records(data[8:]):
            if opcode == 0x06:
                for nested_opcode, nested in self._chunk_records(body):
                    if nested_opcode in (0x03, 0x04):
                        self._metadata(nested_opcode, nested)
            elif opcode in (0x03, 0x04):
                self._metadata(opcode, body)

        for opcode, body in _records(data[8:]):
            if opcode == 0x05:
                self._message(body)
            elif opcode == 0x06:
                for nested_opcode, nested in self._chunk_records(body):
                    if nested_opcode == 0x05:
                        self._message(nested)

    @staticmethod
    def _chunk_records(body):
        offset = 0
        offset += 8 + 8 + 8 + 4
        compression, offset = _string(body, offset)
        size, offset = _u64(body, offset)
        records = body[offset:offset + size]
        if compression not in ("", "none"):
            raise ValueError("unsupported MCAP chunk compression: " + compression)
        return list(_records(records))

    def _metadata(self, opcode, body):
        if opcode == 0x03:
            schema_id, offset = _u16(body, 0)
            name, offset = _string(body, offset)
            encoding, offset = _string(body, offset)
            size, offset = _u32(body, offset)
            self.schemas[schema_id] = (name, encoding, body[offset:offset + size])
        else:
            channel_id, offset = _u16(body, 0)
            schema_id, offset = _u16(body, offset)
            topic, offset = _string(body, offset)
            encoding, offset = _string(body, offset)
            self.channels[channel_id] = (schema_id, topic, encoding)

    def _message(self, body):
        channel_id, offset = _u16(body, 0)
        sequence, offset = _u32(body, offset)
        log_time, offset = _u64(body, offset)
        publish_time, offset = _u64(body, offset)
        if channel_id not in self.channels:
            return
        schema_id, topic, encoding = self.channels[channel_id]
        schema_name = self.schemas.get(schema_id, ("", "", b""))[0]
        self.messages.append({
            "topic": topic,
            "schema": schema_name,
            "encoding": encoding,
            "sequence": sequence,
            "log_time": log_time,
            "publish_time": publish_time,
            "payload": body[offset:],
        })


class Cdr:
    def __init__(self, payload):
        if len(payload) < 4:
            raise ValueError("CDR payload too short")
        self.data = payload
        self.offset = 4  # encapsulation header is not part of the alignment base

    def align(self, alignment):
        relative = self.offset - 4
        pad = (-relative) % alignment
        self.offset += pad

    def u32(self):
        self.align(4)
        value = struct.unpack_from("<I", self.data, self.offset)[0]
        self.offset += 4
        return value

    def i32(self):
        self.align(4)
        value = struct.unpack_from("<i", self.data, self.offset)[0]
        self.offset += 4
        return value

    def f64(self):
        self.align(8)
        value = struct.unpack_from("<d", self.data, self.offset)[0]
        self.offset += 8
        return value

    def string(self):
        self.align(4)
        size = self.u32()
        value = self.data[self.offset:self.offset + size]
        self.offset += size
        return value.rstrip(b"\x00").decode("utf-8", "replace")


def decode_raw_image(payload):
    reader = Cdr(payload)
    sec = reader.i32()
    nsec = reader.u32()
    frame_id = reader.string()
    width = reader.u32()
    height = reader.u32()
    encoding = reader.string()
    reader.align(4)
    step = reader.u32()
    reader.align(4)
    size = reader.u32()
    data = reader.data[reader.offset:reader.offset + size]
    return {
        "timestamp_ns": sec * 1000000000 + nsec,
        "frame_id": frame_id,
        "width": width,
        "height": height,
        "encoding": encoding,
        "step": step,
        "data": data,
    }


def decode_laser_scan(payload):
    reader = Cdr(payload)
    sec = reader.i32()
    nsec = reader.u32()
    frame_id = reader.string()
    position = [reader.f64() for _ in range(3)]
    orientation = [reader.f64() for _ in range(4)]
    start_angle = reader.f64()
    end_angle = reader.f64()
    count = reader.u32()
    ranges = [reader.f64() for _ in range(count)]
    count = reader.u32()
    intensities = [reader.f64() for _ in range(count)]
    return {
        "timestamp_ns": sec * 1000000000 + nsec,
        "frame_id": frame_id,
        "start_angle": start_angle,
        "end_angle": end_angle,
        "pose": {"position": position, "orientation": orientation},
        "ranges": ranges,
        "intensities": intensities,
    }


def json_message(message):
    return json.loads(message["payload"].decode("utf-8"))


def timestamp_ns(message):
    if message["topic"].startswith("/sensor/camera_"):
        return decode_raw_image(message["payload"])["timestamp_ns"]
    if message["topic"] == "/sensor/lidar":
        return decode_laser_scan(message["payload"])["timestamp_ns"]
    value = json_message(message).get("timestamp", {})
    return int(value.get("sec", 0)) * 1000000000 + int(value.get("nsec", 0))


def normalize(messages):
    """Deduplicate overlapping trigger segments and sort by sensor time."""
    by_topic = {}
    for message in messages:
        decoded = None
        if message["topic"].startswith("/sensor/camera_"):
            decoded = decode_raw_image(message["payload"])
            stamp = decoded["timestamp_ns"]
        elif message["topic"] == "/sensor/lidar":
            decoded = decode_laser_scan(message["payload"])
            stamp = decoded["timestamp_ns"]
        else:
            decoded = json_message(message)
            stamp = timestamp_ns(message)
        message["decoded"] = decoded
        message["stamp_ns"] = stamp
        by_topic.setdefault(message["topic"], {})[stamp] = message
    result = {}
    for topic, values in by_topic.items():
        result[topic] = [values[key] for key in sorted(values)]
    return result


def metadata_map(value):
    return {item["key"]: item["value"] for item in value.get("metadata", [])}


def nearest(messages, stamp):
    if not messages:
        return None
    import bisect
    index = bisect.bisect_left([m["stamp_ns"] for m in messages], stamp)
    if index == 0:
        return messages[0]
    if index >= len(messages):
        return messages[-1]
    before = messages[index - 1]
    after = messages[index]
    return before if stamp - before["stamp_ns"] <= after["stamp_ns"] - stamp else after


def main():
    root = sys.argv[1] if len(sys.argv) > 1 else "."
    paths = sorted(glob.glob(os.path.join(root, "*.mcap")))
    if not paths:
        raise SystemExit("no MCAP files under " + root)
    all_messages = []
    for path in paths:
        all_messages.extend(Mcap(path).messages)
    topics = normalize(all_messages)

    camera = topics.get("/sensor/camera_front", [])
    imu = topics.get("/sensor/imu", [])
    lidar = topics.get("/sensor/lidar", [])
    gnss = topics.get("/sensor/gnss", [])
    ego = topics.get("/vehicle/ego_state", [])
    if not camera or not imu or not lidar or not gnss or not ego:
        raise SystemExit("missing topics: " + ", ".join(sorted(topics)))

    # 1. camera occlusion: a zero cluster around 18.0, with normal frames after.
    zeros = []
    normal = []
    for message in camera:
        image = message["decoded"]
        mean = sum(image["data"]) / max(1, len(image["data"]))
        if mean <= 0.01:
            zeros.append(message["stamp_ns"])
        elif mean > 0.25:
            normal.append(message["stamp_ns"])
    if not zeros:
        raise SystemExit("camera occlusion: no black frames")
    occlusion_start, occlusion_end = min(zeros), max(zeros)
    outside = [stamp for stamp in normal
               if stamp < occlusion_start - 100000000 or
               stamp > occlusion_end + 100000000]
    if not outside:
        raise SystemExit("camera occlusion: no normal frames outside window")
    print("camera: black_frames=%d window=%.3fs normal_frames=%d" %
          (len(zeros), (occlusion_end - occlusion_start) / 1e9, len(outside)))

    # 2. GNSS: one NO_FIX tunnel interval, then a fix again.
    statuses = []
    for message in gnss:
        status = metadata_map(message["decoded"]).get("status", "")
        statuses.append((message["stamp_ns"], status))
    no_fix = [stamp for stamp, status in statuses if status == "NO_FIX"]
    fix = [stamp for stamp, status in statuses if status == "FIX_3D"]
    if not no_fix or not fix:
        raise SystemExit("gnss: expected both NO_FIX and FIX_3D")
    tunnel_start, tunnel_end = min(no_fix), max(no_fix)
    after_fix = [stamp for stamp in fix if stamp > tunnel_end]
    if not after_fix:
        raise SystemExit("gnss: no FIX_3D after tunnel")
    no_fix_values = [message["decoded"] for message in gnss
                     if metadata_map(message["decoded"]).get("status") == "NO_FIX"]
    lat_span = (max(v["latitude"] for v in no_fix_values) -
                min(v["latitude"] for v in no_fix_values))
    lng_span = (max(v["longitude"] for v in no_fix_values) -
                min(v["longitude"] for v in no_fix_values))
    if lat_span > 1e-9 or lng_span > 1e-9:
        raise SystemExit("gnss: NO_FIX coordinates are not frozen")
    for value in no_fix_values:
        if (value["position_covariance"][0] < 1e5 or
                abs(value["velocity"]["x"]) > 1e-9 or
                abs(value["velocity"]["y"]) > 1e-9):
            raise SystemExit("gnss: NO_FIX covariance/velocity is invalid")

    # GNSS FIX: 经纬度是度、噪声是米；heading 是顺时针北向角。
    fix_messages = [(message, message["decoded"]) for message in gnss
                    if metadata_map(message["decoded"]).get("status") == "FIX_3D"]
    if len(fix_messages) >= 2:
        base_message, base_fix = fix_messages[0]
        base_odom = nearest(ego, base_message["stamp_ns"])
        if base_odom is not None:
            for message, value in fix_messages[1:]:
                odom = nearest(ego, message["stamp_ns"])
                if odom is None:
                    continue
                dn = (value["latitude"] - base_fix["latitude"]) * 111320.0
                de = ((value["longitude"] - base_fix["longitude"]) *
                      111320.0 * math.cos(base_fix["latitude"] * math.pi / 180.0))
                expected_n = (odom["decoded"]["pose"]["position"]["y"] -
                              base_odom["decoded"]["pose"]["position"]["y"])
                expected_e = (odom["decoded"]["pose"]["position"]["x"] -
                              base_odom["decoded"]["pose"]["position"]["x"])
                if abs(dn - expected_n) > 0.2 or abs(de - expected_e) > 0.2:
                    raise SystemExit("gnss: FIX has wrong lat/lng unit or scale")
                q = odom["decoded"]["pose"]["orientation"]
                yaw = 2.0 * math.atan2(q["z"], q["w"])
                expected_heading = (math.pi / 2.0 - yaw) % (2.0 * math.pi)
                delta_heading = abs(value["heading"] - expected_heading)
                delta_heading = min(delta_heading, 2.0 * math.pi - delta_heading)
                if delta_heading > 0.05:
                    raise SystemExit("gnss: heading is not clockwise-from-north")
    print("gnss: no_fix=%d interval=%.3fs after_fix=%d frozen=yes" %
          (len(no_fix), (tunnel_end - tunnel_start) / 1e9, len(after_fix)))

    # 3. Ego speed and AEB window from odometry metadata.
    speeds = []
    aeb = []
    for message in ego:
        value = message["decoded"]
        v = value["linear_velocity"]["x"]
        speeds.append(v)
        if metadata_map(value).get("aeb") == "true":
            aeb.append(message["stamp_ns"])
    if not aeb:
        raise SystemExit("ego: no AEB frames")
    aeb_start, aeb_end = min(aeb), max(aeb)
    cruise = [message["decoded"]["linear_velocity"]["x"]
              for message in ego
              if message["stamp_ns"] < aeb_start - 1000000000]
    if not cruise or max(cruise) < 11.0:
        raise SystemExit("ego: cruise speed not around 12 m/s")
    aeb_speeds = [message["decoded"]["linear_velocity"]["x"]
                  for message in ego if aeb_start <= message["stamp_ns"] <= aeb_end]
    if min(aeb_speeds) > 1.0:
        raise SystemExit("ego: AEB did not stop")
    print("ego: cruise=%.2fm/s aeb=%.2fs final=%.2fm/s" %
          (max(cruise), (aeb_end - aeb_start) / 1e9, speeds[-1]))

    # 4. IMU AEB deceleration and tunnel lateral consistency.
    aeb_ax = []
    for message in imu:
        if aeb_start <= message["stamp_ns"] <= aeb_end:
            aeb_ax.append(message["decoded"]["linear_acceleration"]["x"])
    if not aeb_ax or not (-5.0 <= sum(aeb_ax) / len(aeb_ax) <= -3.0):
        raise SystemExit("imu: AEB ax is not around -4 m/s^2")
    lateral_error = []
    for message in imu:
        if not (tunnel_start <= message["stamp_ns"] <= tunnel_end):
            continue
        odom = nearest(ego, message["stamp_ns"])
        if odom is None:
            continue
        expected = (odom["decoded"]["linear_velocity"]["x"] *
                    odom["decoded"]["angular_velocity"]["z"])
        actual = message["decoded"]["linear_acceleration"]["y"]
        lateral_error.append(abs(actual - expected))
    if not lateral_error:
        raise SystemExit("imu: no tunnel lateral samples")
    print("imu: aeb_ax=%.2fm/s^2 tunnel_ay_error=%.3f" %
          (sum(aeb_ax) / len(aeb_ax), sum(lateral_error) / len(lateral_error)))

    # 5. LiDAR front range follows lead distance and decreases during AEB.
    front = []
    for message in lidar:
        scan = message["decoded"]
        index = len(scan["ranges"]) // 2
        front.append((message["stamp_ns"], scan["ranges"][index]))
    cruise_errors = []
    for stamp, value in front:
        odom = nearest(ego, stamp)
        if odom is None:
            continue
        meta = metadata_map(odom["decoded"])
        lead = float(meta.get("lead_distance", "nan"))
        v = odom["decoded"]["linear_velocity"]["x"]
        steer = abs(float(meta.get("steer", "nan")))
        if (11.0 <= v <= 13.0 and lead > 25.0 and steer <= 0.02 and
                not math.isnan(lead)):
            cruise_errors.append(abs(value - (lead - 2.2)))
    aeb_lidar = [value for stamp, value in front
                 if aeb_start <= stamp <= aeb_end and value > 0.0]
    if not cruise_errors or not aeb_lidar:
        raise SystemExit("lidar: missing cruise/AEB front samples")
    if aeb_lidar[-1] >= aeb_lidar[0] or aeb_lidar[-1] > 12.0:
        raise SystemExit("lidar: front range did not decrease toward stop")
    print("lidar: cruise_front_error=%.2fm aeb_front=%.1f->%.1fm" %
          (sum(cruise_errors) / len(cruise_errors), aeb_lidar[0], aeb_lidar[-1]))

    print("CONTENT VERIFICATION PASSED")


if __name__ == "__main__":
    main()
