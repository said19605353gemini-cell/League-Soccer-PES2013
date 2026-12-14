#ifndef _HPP_HUMANOID_GLTF_SKINNING
#define _HPP_HUMANOID_GLTF_SKINNING

#include <string>
#include <vector>

#include "base/math/matrix4.hpp"
#include "base/math/quaternion.hpp"
#include "base/math/vector3.hpp"

namespace blunted {

// Builds a mapping from glTF skin joint index -> engine HumanoidBase::joints[] index.
// Any unmatched joint falls back safely to index 0 (root/body).
std::vector<int> BuildRetargetMap(const std::vector<std::string>& gltfJointNames,
                                  const std::vector<std::string>& engineJointNames);

// Computes a single row-major rigid skinning Matrix4 reproducing HumanoidBase's CPU formula:
//   v' = Rotate(v - restOrigPos * zMultiplier, currentRot) + currentPos * zMultiplier
Matrix4 ComputeSkinMatrix(const Vector3& restOrigPos, const Vector3& currentPos,
                          const Quaternion& currentRot, float zMultiplier);

}  // namespace blunted

#endif
