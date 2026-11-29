#pragma once

#include <vector>

#include <foxglove/schemas/flatbuffer/all.hpp>

namespace foxglove::schemas::flatbuffer::manifest {

inline std::vector<foxglove::Schema> all_schemas() {
  return {
    ArrowPrimitive::schema(),
    ByteVector::schema(),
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
    Point3::schema(),
    Point3InFrame::schema(),
    PointCloud::schema(),
    PointsAnnotation::schema(),
    Pose::schema(),
    PoseInFrame::schema(),
    PosesInFrame::schema(),
    Quaternion::schema(),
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
    Vector3::schema(),
    VoxelGrid::schema(),
  };
}

}  // namespace foxglove::schemas::flatbuffer::manifest
