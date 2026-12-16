#include "gltf_skinning.hpp"

#include <unordered_map>

namespace blunted {

std::vector<int> BuildRetargetMap(const std::vector<std::string>& gltfJointNames,
                                  const std::vector<std::string>& engineJointNames) {
  std::unordered_map<std::string, int> byName;
  byName.reserve(engineJointNames.size());
  for (size_t i = 0; i < engineJointNames.size(); ++i) {
    byName[engineJointNames[i]] = static_cast<int>(i);
  }

  std::vector<int> mapping(gltfJointNames.size(), 0);
  for (size_t i = 0; i < gltfJointNames.size(); ++i) {
    auto it = byName.find(gltfJointNames[i]);
    if (it != byName.end()) {
      mapping[i] = it->second;
    }
  }
  return mapping;
}

Matrix4 ComputeSkinMatrix(const Vector3& restOrigPos, const Vector3& currentPos,
                          const Quaternion& currentRot, float zMultiplier) {
  Vector3 rotatedOrig = restOrigPos * zMultiplier;
  rotatedOrig.Rotate(currentRot);
  const Vector3 translation = currentPos * zMultiplier - rotatedOrig;

  Matrix4 m;
  m.Construct(translation, Vector3(1.0f, 1.0f, 1.0f), currentRot);
  return m;
}

SkinJointPose ComputeSkinJointPose(const Vector3& restOrigPos, const Vector3& currentPos,
                                   const Quaternion& currentRot, float zMultiplier) {
  Vector3 rotatedOrig = restOrigPos * zMultiplier;
  rotatedOrig.Rotate(currentRot);
  const Vector3 translation = currentPos * zMultiplier - rotatedOrig;

  SkinJointPose pose{};
  pose.rot[0] = static_cast<float>(currentRot.elements[0]);
  pose.rot[1] = static_cast<float>(currentRot.elements[1]);
  pose.rot[2] = static_cast<float>(currentRot.elements[2]);
  pose.rot[3] = static_cast<float>(currentRot.elements[3]);
  pose.trans[0] = static_cast<float>(translation.coords[0]);
  pose.trans[1] = static_cast<float>(translation.coords[1]);
  pose.trans[2] = static_cast<float>(translation.coords[2]);
  pose.trans[3] = 0.0f;
  return pose;
}

}  // namespace blunted
