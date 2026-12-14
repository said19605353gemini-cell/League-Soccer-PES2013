#ifndef _HPP_HUMANOID_IK
#define _HPP_HUMANOID_IK

#include <string>
#include <vector>

#include "base/math/quaternion.hpp"
#include "base/math/vector3.hpp"

namespace blunted {

struct IKPoseJoint {
  Vector3 position;
  Quaternion orientation;
};

struct HumanoidIKIndices {
  int neck = -1;
  int leftKnee = -1;
  int leftAnkle = -1;
  int rightKnee = -1;
  int rightAnkle = -1;
};

// Matches engine joint names cleanly regardless of node ordering.
HumanoidIKIndices BuildHumanoidIKIndices(const std::vector<std::string>& jointNames);

// Smoothly cross-fades two joint poses when blendAlpha is in [0, 1].
void CrossFadePose(std::vector<IKPoseJoint>& currentPose,
                   const std::vector<IKPoseJoint>& previousPose, float blendAlpha);

// Prevents cleats/ankles from sinking below groundZ and transfers partial lift into knees.
void ApplyFootGroundingIK(std::vector<IKPoseJoint>& pose, const HumanoidIKIndices& idx,
                          float groundZ = 0.0f);

// Biases the kicking ankle smoothly toward the ball during active kick/pass animations.
void ApplyBallStrikeIK(std::vector<IKPoseJoint>& pose, const HumanoidIKIndices& idx,
                       const Vector3& relBallPos, bool isKickingAnim, bool isLeftFoot,
                       float blendWeight = 0.45f);

// Rotates head/neck toward the ball within natural anatomical yaw/pitch limits.
void ApplyHeadLookAtIK(std::vector<IKPoseJoint>& pose, const HumanoidIKIndices& idx,
                       const Vector3& relBallPos, const Vector3& bodyForward,
                       float blendWeight = 0.32f);

}  // namespace blunted

#endif

