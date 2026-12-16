#ifndef _HPP_OBJECT_GEOMETRY
#define _HPP_OBJECT_GEOMETRY

#include "base/math/matrix4.hpp"
#include "base/math/vector3.hpp"
#include "defines.hpp"
#include "scene/object.hpp"
#include "scene/resources/geometrydata.hpp"
#include "types/interpreter.hpp"
#include "types/resource.hpp"

namespace blunted {

struct SkinJointPose {
  float rot[4];    // quaternion x, y, z, w
  float trans[4];  // translation x, y, z, unused
};

class Geometry : public Object {
public:
  Geometry(const std::string& name, e_ObjectType objectType = e_ObjectType_Geometry);
  Geometry(const Geometry& src, const std::string& postfix);
  virtual ~Geometry();

  virtual void Exit();

  void SetGeometryData(boost::intrusive_ptr<Resource<GeometryData>> geometryData);
  boost::intrusive_ptr<Resource<GeometryData>> GetGeometryData();

  virtual void OnUpdateGeometryData(bool updateMaterials = true);
  void SetSkinMatrices(const std::vector<Matrix4>& matrices);
  void SetSkinJointPoses(const std::vector<SkinJointPose>& poses);
  const std::vector<Matrix4>& GetSkinMatrices() const { return skinMatrices; }
  const std::vector<SkinJointPose>& GetSkinJointPoses() const { return skinJointPoses; }

  virtual void Poke(e_SystemType targetSystemType);

  virtual void RecursiveUpdateSpatialData(e_SpatialDataType spatialDataType,
                                          e_SystemType excludeSystem = e_SystemType_None);

  virtual AABB GetAABB() const;

  virtual void ApplyForceAtRelativePosition(float force, const Vector3& direction,
                                            const Vector3& position);

protected:
  boost::intrusive_ptr<Resource<GeometryData>> geometryData;
  std::vector<Matrix4> skinMatrices;
  std::vector<SkinJointPose> skinJointPoses;
};

class IGeometryInterpreter : public Interpreter {
public:
  virtual void OnLoad(boost::intrusive_ptr<Geometry> geom) = 0;
  virtual void OnUpdateGeometry(boost::intrusive_ptr<Geometry> geometry, bool updateMaterials) = 0;
  virtual void OnUpdateSkinMatrices(const std::vector<Matrix4>& matrices) {}
  virtual void OnUpdateSkinJointPoses(const std::vector<SkinJointPose>& poses) {}
  virtual void OnUnload() = 0;
  virtual void OnMove(const Vector3& position) = 0;
  virtual void OnRotate(const Quaternion& rotation) = 0;

  virtual void OnPoke() = 0;

  virtual void ApplyForceAtRelativePosition(float, const Vector3&, const Vector3&){};

protected:
};

}  // namespace blunted

#endif
