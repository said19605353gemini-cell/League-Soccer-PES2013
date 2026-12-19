#ifndef _HPP_LOADERS_GLTFLOADER
#define _HPP_LOADERS_GLTFLOADER

#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include "base/math/matrix4.hpp"
#include "base/math/vector3.hpp"

#include "managers/resourcemanager.hpp"
#include "scene/resources/geometrydata.hpp"

namespace blunted {

struct GltfPrimitive {
  std::string materialName;
  std::string diffuseTexture;
  std::string normalTexture;
  float shininess = 0.1f;
  float specularAmount = 0.04f;

  std::vector<Vector3> positions;
  std::vector<Vector3> normals;
  std::vector<Vector3> texcoords;
  std::vector<Vector3> tangents;
  std::vector<Vector3> bitangents;
  std::vector<std::array<uint8_t, 4>> joints;
  std::vector<std::array<float, 4>> weights;
  std::vector<uint32_t> indices;
};

struct GltfSkin {
  std::vector<std::string> jointNames;
  std::vector<Matrix4> inverseBindMatrices;
};

struct GltfModel {
  std::vector<GltfPrimitive> primitives;
  GltfSkin skin;
};

bool LoadGlbModel(const std::string& filename, GltfModel& outModel,
                  std::string* outError = nullptr);

// Thread-safe process-wide cache for repeated player instantiation. Returns nullptr on load failure.
const GltfModel* GetCachedGlbModel(const std::string& filename);

class GltfGeometryLoader : public Loader<GeometryData> {
public:
  GltfGeometryLoader() = default;
  virtual ~GltfGeometryLoader() = default;
  virtual void Load(const std::string& filename,
                    boost::intrusive_ptr<Resource<GeometryData>> resource) override;
};

}  // namespace blunted

#endif
