#pragma once

#include <vector>

#include <foxglove/schemas/ros2/all.hpp>

namespace foxglove::schemas::ros2::manifest {

inline std::vector<foxglove::Schema> all_schemas() {
  return {
    ArrowPrimitive::schema(),
    CameraCalibration::schema(),
    CircleAnnotation::schema(),
    Color::schema(),
    CompressedAudio::schema(),
    CompressedImage::schema(),
    CompressedPointCloud::schema(),
    CompressedVideo::schema(),
    CubePrimitive::schema(),
    CylinderPrimitive::schema(),
    Event::schema(),
    FrameTransform::schema(),
    FrameTransforms::schema(),
    GeoJSON::schema(),
    Grid::schema(),
    ImageAnnotations::schema(),
    JointState::schema(),
    JointStates::schema(),
    KeyValuePair::schema(),
    LaserScan::schema(),
    LinePrimitive::schema(),
    LocationFix::schema(),
    LocationFixes::schema(),
    Log::schema(),
    ModelPrimitive::schema(),
    Odometry::schema(),
    PackedElementField::schema(),
    Point2::schema(),
    PointCloud::schema(),
    PointsAnnotation::schema(),
    PoseInFrame::schema(),
    PosesInFrame::schema(),
    RawAudio::schema(),
    RawImage::schema(),
    SceneEntity::schema(),
    SceneEntityDeletion::schema(),
    SceneUpdate::schema(),
    SpherePrimitive::schema(),
    TextAnnotation::schema(),
    TextPrimitive::schema(),
    TriangleListPrimitive::schema(),
    Vector2::schema(),
    VoxelGrid::schema(),
  };
}

}  // namespace foxglove::schemas::ros2::manifest
