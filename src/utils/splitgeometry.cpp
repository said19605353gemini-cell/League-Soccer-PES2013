#include "splitgeometry.hpp"

#include <atomic>
#include <cmath>
#include <cstring>
#include <map>
#include <utility>

#include "base/geometry/trianglemeshutils.hpp"
#include "base/utils.hpp"
#include "managers/resourcemanagerpool.hpp"
#include "scene/objectfactory.hpp"

namespace blunted {

struct GeomIndex {
  float x;
  float y;
  boost::intrusive_ptr<Resource<GeometryData>> geomData;
};

boost::intrusive_ptr<Resource<GeometryData>> GetGridGeom(const std::string& name,
                                                         std::shared_ptr<Scene3D> scene3D,
                                                         std::vector<GeomIndex>& geomVec,
                                                         const AABB& aabb, float gridSize,
                                                         uint64_t splitGen) {
  // calculate grid position

  Vector3 center;
  aabb.GetCenter(center);
  // center.Print();

  float x, y;

  float index = center.coords[0] / gridSize;
  int intIndex = int(round(index));
  x = gridSize * intIndex;

  index = center.coords[1] / gridSize;
  intIndex = int(round(index));
  y = gridSize * intIndex;

  // check if geom exists

  for (int i = 0; i < (signed int)geomVec.size(); i++) {
    if (geomVec.at(i).x == x && geomVec.at(i).y == y) {
      // printf("%f %f %f %f\n", geomVec.at(i).x, x, geomVec.at(i).y, y);
      return geomVec.at(i).geomData;  // found! return geomdata
    }
  }

  // not found! create geomdata

  GeomIndex newIndex;
  newIndex.x = x;
  newIndex.y = y;
  newIndex.geomData =
      ResourceManagerPool::GetInstance()
          .GetManager<GeometryData>(e_ResourceType_GeometryData)
          ->Fetch(name + " gridGeomData #" + std::to_string(splitGen) + " @ " + int_to_str(x) +
                      ", " + int_to_str(y),
                  false, false);
  geomVec.push_back(newIndex);

  return newIndex.geomData;
}

boost::intrusive_ptr<Node> SplitGeometry(std::shared_ptr<Scene3D> scene3D,
                                         boost::intrusive_ptr<Geometry> source, float gridSize,
                                         bool splitTriangles) {
  static std::atomic<uint64_t> sSplitGeomGeneration{0};
  const uint64_t splitGen = ++sSplitGeomGeneration;

  boost::intrusive_ptr<Node> resultNode(new Node(source->GetName()));

  std::vector<GeomIndex> geomVec;

  // iterate trianglemeshes
  boost::intrusive_ptr<Resource<GeometryData>> geomData = source->GetGeometryData();

  geomData->resourceMutex.lock();  // lock all the time, else triangle meshes might get altered

  std::vector<MaterializedTriangleMesh> tmeshes = geomData->GetResource()->GetTriangleMeshes();
  const int elemCount = GetTriangleMeshElementCount();

  // printf("%i subgeoms found\n", tmeshes.size());
  for (int i = 0; i < (signed int)tmeshes.size(); i++) {
    const auto& tm = tmeshes.at(i);
    if (splitTriangles && tm.vertices && tm.verticesDataSize > 0 && gridSize > 0.1f) {
      const int planeFloats = tm.verticesDataSize / elemCount;
      const int vertCount = planeFloats / 3;
      const int triCount =
          tm.indices.empty() ? (vertCount / 3) : (static_cast<int>(tm.indices.size()) / 3);
      std::map<std::pair<int, int>, std::vector<int>> buckets;
      for (int t = 0; t < triCount; ++t) {
        const int i0 = tm.indices.empty() ? (t * 3 + 0) : static_cast<int>(tm.indices[t * 3 + 0]);
        const int i1 = tm.indices.empty() ? (t * 3 + 1) : static_cast<int>(tm.indices[t * 3 + 1]);
        const int i2 = tm.indices.empty() ? (t * 3 + 2) : static_cast<int>(tm.indices[t * 3 + 2]);
        if (i0 < 0 || i1 < 0 || i2 < 0 || i0 >= vertCount || i1 >= vertCount || i2 >= vertCount) {
          continue;
        }
        const float cx = (tm.vertices[i0 * 3 + 0] + tm.vertices[i1 * 3 + 0] + tm.vertices[i2 * 3 + 0]) /
                         3.0f;
        const float cy = (tm.vertices[i0 * 3 + 1] + tm.vertices[i1 * 3 + 1] + tm.vertices[i2 * 3 + 1]) /
                         3.0f;
        const int gx = static_cast<int>(std::lround(cx / gridSize));
        const int gy = static_cast<int>(std::lround(cy / gridSize));
        auto& b = buckets[{gx, gy}];
        b.push_back(i0);
        b.push_back(i1);
        b.push_back(i2);
      }
      std::vector<unsigned int> emptyIndices;
      for (const auto& kv : buckets) {
        const auto& vertsIdx = kv.second;
        const int bVertCount = static_cast<int>(vertsIdx.size());
        if (bVertCount <= 0) {
          continue;
        }
        const int bPlaneFloats = bVertCount * 3;
        const int bTotalFloats = bPlaneFloats * elemCount;
        float* bucketVerts = new float[bTotalFloats];
        for (int e = 0; e < elemCount; ++e) {
          float* dstPlane = bucketVerts + e * bPlaneFloats;
          const float* srcPlane = tm.vertices + e * planeFloats;
          for (int k = 0; k < bVertCount; ++k) {
            const int vi = vertsIdx[k];
            dstPlane[k * 3 + 0] = srcPlane[vi * 3 + 0];
            dstPlane[k * 3 + 1] = srcPlane[vi * 3 + 1];
            dstPlane[k * 3 + 2] = srcPlane[vi * 3 + 2];
          }
        }
        AABB cellAabb;
        const float cellX = static_cast<float>(kv.first.first) * gridSize;
        const float cellY = static_cast<float>(kv.first.second) * gridSize;
        cellAabb.SetMinXYZ(Vector3(cellX - gridSize * 0.5f, cellY - gridSize * 0.5f, 0.0f));
        cellAabb.SetMaxXYZ(Vector3(cellX + gridSize * 0.5f, cellY + gridSize * 0.5f, 0.0f));
        boost::intrusive_ptr<Resource<GeometryData>> subGeomData =
            GetGridGeom(source->GetName(), scene3D, geomVec, cellAabb, gridSize, splitGen);
        subGeomData->resourceMutex.lock();
        subGeomData->GetResource()->AddTriangleMesh(tm.material, bucketVerts, bTotalFloats,
                                                    emptyIndices);
        subGeomData->resourceMutex.unlock();
      }
      continue;
    }

    std::vector<unsigned int> indices;  // empty == don't use indices
    AABB aabb =
        GetTriangleMeshAABB(tm.vertices, tm.verticesDataSize, indices);
    boost::intrusive_ptr<Resource<GeometryData>> subGeomData =
        GetGridGeom(source->GetName(), scene3D, geomVec, aabb, gridSize, splitGen);

    float* newTMesh = new float[tm.verticesDataSize];
    memcpy(newTMesh, tm.vertices, tm.verticesDataSize * sizeof(float));
    subGeomData->resourceMutex.lock();
    subGeomData->GetResource()->AddTriangleMesh(tm.material, newTMesh,
                                                tm.verticesDataSize, indices);
    subGeomData->resourceMutex.unlock();
  }

  geomData->resourceMutex.unlock();

  for (int i = 0; i < (signed int)geomVec.size(); i++) {
    float x = geomVec.at(i).x;
    float y = geomVec.at(i).y;
    boost::intrusive_ptr<Geometry> geom =
        boost::static_pointer_cast<Geometry>(ObjectFactory::GetInstance().CreateObject(
            source->GetName() + " gridGeom @ " + int_to_str(x) + ", " + int_to_str(y),
            e_ObjectType_Geometry));
    scene3D->CreateSystemObjects(geom);
    geom->SetGeometryData(geomVec.at(i).geomData);
    resultNode->AddObject(geom);
  }

  return resultNode;
}

}  // namespace blunted
