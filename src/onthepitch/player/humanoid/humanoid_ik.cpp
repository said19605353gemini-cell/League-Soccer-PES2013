#include "humanoid_ik.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace blunted {

namespace {

std::string ToLowerCopy(const std::string& s) {
  std::string out = s;
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

float ClampF(float v, float lo, float hi) {
  return std::max(lo, std::min(hi, v));
}

}  // namespace

HumanoidIKIndices BuildHumanoidIKIndices(const std::vector<std::string>& jointNames) {
  HumanoidIKIndices idx;
  for (int i = 0; i < static_cast<int>(jointNames.size()); ++i) {
    const std::string n = ToLowerCopy(jointNames[i]);
    if (n == "neck" || n == "head") {
      idx.neck = i;
    } else if (n == "left_knee") {
      idx.leftKnee = i;
    } else if (n == "left_ankle") {
      idx.leftAnkle = i;
    } else if (n == "right_knee") {
      idx.rightKnee = i;
    } else if (n == "right_ankle") {
      idx.rightAnkle = i;
    }
  }
  return idx;
}

void CrossFadePose(std::vector<IKPoseJoint>& currentPose,
                   const std::vector<IKPoseJoint>& previousPose, float blendAlpha) {
  if (currentPose.size() != previousPose.size()) {
    return;
  }
  const float alpha = ClampF(blendAlpha, 0.0f, 1.0f);
  if (alpha >= 0.999f) {
    return;
  }
  for (size_t i = 0; i < currentPose.size(); ++i) {
    currentPose[i].position =
        previousPose[i].position * (1.0f - alpha) + currentPose[i].position * alpha;
    currentPose[i].orientation =
        previousPose[i].orientation.GetSlerped(alpha, currentPose[i].orientation).GetNormalized();
  }
}

void ApplyFootGroundingIK(std::vector<IKPoseJoint>& pose, const HumanoidIKIndices& idx,
                          float groundZ) {
  const float minAnkleZ = groundZ + 0.085f;
  auto clampLeg = [&](int ankleIdx, int kneeIdx) {
    if (ankleIdx < 0 || ankleIdx >= static_cast<int>(pose.size())) {
      return;
    }
    const float dz = minAnkleZ - pose[ankleIdx].position.coords[2];
    if (dz > 0.0f) {
      const float clampedDz = std::min(dz, 0.30f);
      pose[ankleIdx].position.coords[2] += clampedDz;
      if (kneeIdx >= 0 && kneeIdx < static_cast<int>(pose.size())) {
        pose[kneeIdx].position.coords[2] += clampedDz * 0.45f;
      }
    }
  };
  clampLeg(idx.leftAnkle, idx.leftKnee);
  clampLeg(idx.rightAnkle, idx.rightKnee);
}

void ApplyBallStrikeIK(std::vector<IKPoseJoint>& pose, const HumanoidIKIndices& idx,
                       const Vector3& relBallPos, bool isKickingAnim, bool isLeftFoot,
                       float blendWeight) {
  if (!isKickingAnim) {
    return;
  }
  const int ankleIdx = isLeftFoot ? idx.leftAnkle : idx.rightAnkle;
  const int kneeIdx = isLeftFoot ? idx.leftKnee : idx.rightKnee;
  if (ankleIdx < 0 || ankleIdx >= static_cast<int>(pose.size())) {
    return;
  }

  const float w = ClampF(blendWeight, 0.0f, 1.0f);
  if (w <= 1e-4f) {
    return;
  }

  const Vector3 anklePos = pose[ankleIdx].position;
  Vector3 delta = relBallPos - anklePos;
  const float dist = delta.GetLength();
  if (dist > 1.15f || dist < 1e-4f) {
    return;
  }

  // Cap IK foot reach to keep leg proportions plausible
  const float reach = std::min(dist * w, 0.16f);
  const Vector3 shift = delta.GetNormalized(Vector3(0)) * reach;
  pose[ankleIdx].position += shift;
  pose[ankleIdx].position.coords[2] = std::max(pose[ankleIdx].position.coords[2], 0.085f);
  if (kneeIdx >= 0 && kneeIdx < static_cast<int>(pose.size())) {
    pose[kneeIdx].position += shift * 0.35f;
  }
}

void ApplyHeadLookAtIK(std::vector<IKPoseJoint>& pose, const HumanoidIKIndices& idx,
                       const Vector3& relBallPos, const Vector3& bodyForward, float blendWeight) {
  if (idx.neck < 0 || idx.neck >= static_cast<int>(pose.size())) {
    return;
  }
  const float w = ClampF(blendWeight, 0.0f, 1.0f);
  if (w <= 1e-4f) {
    return;
  }

  const Vector3 toBall = relBallPos - pose[idx.neck].position;
  const Vector3 fwd2D = bodyForward.Get2D().GetNormalized(Vector3(1, 0, 0));
  const Vector3 dir2D = toBall.Get2D().GetNormalized(fwd2D);

  const float crossZ = fwd2D.coords[0] * dir2D.coords[1] - fwd2D.coords[1] * dir2D.coords[0];
  const float dotXY = ClampF(fwd2D.coords[0] * dir2D.coords[0] + fwd2D.coords[1] * dir2D.coords[1],
                             -1.0f, 1.0f);
  const float rawYaw = std::atan2(crossZ, dotXY);
  const float clampedYaw = ClampF(rawYaw, -0.85f, 0.85f);

  const float horizDist = std::max(0.25f, toBall.Get2D().GetLength());
  const float rawPitch = std::atan2(-toBall.coords[2], horizDist);
  const float clampedPitch = ClampF(rawPitch, -0.35f, 0.45f);

  Quaternion yawQ;
  yawQ.SetAngleAxis(clampedYaw * w, Vector3(0.0f, 0.0f, 1.0f));
  const Vector3 rightAxis(-fwd2D.coords[1], fwd2D.coords[0], 0.0f);
  Quaternion pitchQ;
  pitchQ.SetAngleAxis(clampedPitch * w, rightAxis);

  pose[idx.neck].orientation =
      (yawQ * pitchQ * pose[idx.neck].orientation).GetNormalized();
}

}  // namespace blunted

