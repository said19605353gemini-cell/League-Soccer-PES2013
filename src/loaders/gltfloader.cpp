#include "gltfloader.hpp"
#include "aseloader.hpp"
#define CGLTF_IMPLEMENTATION
#include "cgltf.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <map>
#include <memory>
#include <mutex>

namespace blunted {

namespace {

constexpr uint32_t kGlbMagic = 0x46546C67u;       // "glTF"
constexpr uint32_t kChunkJson = 0x4E4F534Au;      // "JSON"
constexpr uint32_t kChunkBin = 0x004E4942u;       // "BIN\0"
constexpr int kCompUnsignedByte = 5121;
constexpr int kCompUnsignedShort = 5123;
constexpr int kCompUnsignedInt = 5125;
constexpr int kCompFloat = 5126;

struct JsonNode {
  enum class Type { Null, Bool, Number, String, Array, Object };
  Type type = Type::Null;
  bool boolVal = false;
  double numVal = 0.0;
  std::string strVal;
  std::vector<JsonNode> arrayVal;
  std::map<std::string, JsonNode> objectVal;

  const JsonNode* Get(const std::string& key) const {
    if (type != Type::Object)
      return nullptr;
    auto it = objectVal.find(key);
    return it == objectVal.end() ? nullptr : &it->second;
  }

  std::string GetString(const std::string& key, const std::string& def = "") const {
    const JsonNode* n = Get(key);
    return (n && n->type == Type::String) ? n->strVal : def;
  }

  int64_t GetInt(const std::string& key, int64_t def = 0) const {
    const JsonNode* n = Get(key);
    return (n && n->type == Type::Number) ? static_cast<int64_t>(std::llround(n->numVal)) : def;
  }

  double GetDouble(const std::string& key, double def = 0.0) const {
    const JsonNode* n = Get(key);
    return (n && n->type == Type::Number) ? n->numVal : def;
  }
};

class JsonParser {
public:
  explicit JsonParser(const std::string& text) : src(text), pos(0) {}

  bool Parse(JsonNode& out, std::string* err) {
    SkipWs();
    if (!ParseValue(out, err))
      return false;
    SkipWs();
    if (pos != src.size()) {
      if (err)
        *err = "Trailing characters after JSON root";
      return false;
    }
    return true;
  }

private:
  const std::string& src;
  size_t pos;

  void SkipWs() {
    while (pos < src.size() && std::isspace(static_cast<unsigned char>(src[pos])))
      ++pos;
  }

  bool Fail(const std::string& msg, std::string* err) {
    if (err)
      *err = msg;
    return false;
  }

  bool ParseValue(JsonNode& out, std::string* err) {
    SkipWs();
    if (pos >= src.size())
      return Fail("Unexpected end of JSON", err);
    char ch = src[pos];
    if (ch == '{')
      return ParseObject(out, err);
    if (ch == '[')
      return ParseArray(out, err);
    if (ch == '"') {
      out = JsonNode{};
      out.type = JsonNode::Type::String;
      return ParseString(out.strVal, err);
    }
    if (ch == 't' && src.compare(pos, 4, "true") == 0) {
      pos += 4;
      out = JsonNode{};
      out.type = JsonNode::Type::Bool;
      out.boolVal = true;
      return true;
    }
    if (ch == 'f' && src.compare(pos, 5, "false") == 0) {
      pos += 5;
      out = JsonNode{};
      out.type = JsonNode::Type::Bool;
      out.boolVal = false;
      return true;
    }
    if (ch == 'n' && src.compare(pos, 4, "null") == 0) {
      pos += 4;
      out = JsonNode{};
      out.type = JsonNode::Type::Null;
      return true;
    }
    if (ch == '-' || std::isdigit(static_cast<unsigned char>(ch))) {
      char* endPtr = nullptr;
      double val = std::strtod(src.c_str() + pos, &endPtr);
      if (endPtr == src.c_str() + pos)
        return Fail("Invalid JSON number", err);
      pos = static_cast<size_t>(endPtr - src.c_str());
      out = JsonNode{};
      out.type = JsonNode::Type::Number;
      out.numVal = val;
      return true;
    }
    return Fail("Unexpected token in JSON", err);
  }

  bool ParseString(std::string& out, std::string* err) {
    if (pos >= src.size() || src[pos] != '"')
      return Fail("Expected string", err);
    ++pos;
    out.clear();
    while (pos < src.size()) {
      char ch = src[pos++];
      if (ch == '"')
        return true;
      if (ch == '\\') {
        if (pos >= src.size())
          return Fail("Unterminated string escape", err);
        char esc = src[pos++];
        switch (esc) {
          case '"':
          case '\\':
          case '/':
            out.push_back(esc);
            break;
          case 'b':
            out.push_back('\b');
            break;
          case 'f':
            out.push_back('\f');
            break;
          case 'n':
            out.push_back('\n');
            break;
          case 'r':
            out.push_back('\r');
            break;
          case 't':
            out.push_back('\t');
            break;
          case 'u': {
            if (pos + 4 > src.size())
              return Fail("Invalid unicode escape", err);
            unsigned int cp = 0;
            for (int k = 0; k < 4; ++k) {
              char h = src[pos++];
              cp <<= 4;
              if (h >= '0' && h <= '9')
                cp |= static_cast<unsigned int>(h - '0');
              else if (h >= 'a' && h <= 'f')
                cp |= static_cast<unsigned int>(h - 'a' + 10);
              else if (h >= 'A' && h <= 'F')
                cp |= static_cast<unsigned int>(h - 'A' + 10);
              else
                return Fail("Invalid unicode hex digit", err);
            }
            if (cp < 0x80) {
              out.push_back(static_cast<char>(cp));
            } else if (cp < 0x800) {
              out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
              out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else {
              out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
              out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
              out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
            break;
          }
          default:
            return Fail("Unsupported escape character", err);
        }
      } else {
        out.push_back(ch);
      }
    }
    return Fail("Unterminated JSON string", err);
  }

  bool ParseArray(JsonNode& out, std::string* err) {
    ++pos;  // skip '['
    out = JsonNode{};
    out.type = JsonNode::Type::Array;
    SkipWs();
    if (pos < src.size() && src[pos] == ']') {
      ++pos;
      return true;
    }
    while (pos < src.size()) {
      JsonNode elem;
      if (!ParseValue(elem, err))
        return false;
      out.arrayVal.push_back(std::move(elem));
      SkipWs();
      if (pos >= src.size())
        return Fail("Unterminated array", err);
      if (src[pos] == ']') {
        ++pos;
        return true;
      }
      if (src[pos] != ',')
        return Fail("Expected ',' or ']' in array", err);
      ++pos;
    }
    return Fail("Unterminated array", err);
  }

  bool ParseObject(JsonNode& out, std::string* err) {
    ++pos;  // skip '{'
    out = JsonNode{};
    out.type = JsonNode::Type::Object;
    SkipWs();
    if (pos < src.size() && src[pos] == '}') {
      ++pos;
      return true;
    }
    while (pos < src.size()) {
      SkipWs();
      std::string key;
      if (!ParseString(key, err))
        return false;
      SkipWs();
      if (pos >= src.size() || src[pos] != ':')
        return Fail("Expected ':' after key", err);
      ++pos;
      JsonNode val;
      if (!ParseValue(val, err))
        return false;
      out.objectVal[std::move(key)] = std::move(val);
      SkipWs();
      if (pos >= src.size())
        return Fail("Unterminated object", err);
      if (src[pos] == '}') {
        ++pos;
        return true;
      }
      if (src[pos] != ',')
        return Fail("Expected ',' or '}' in object", err);
      ++pos;
    }
    return Fail("Unterminated object", err);
  }
};

uint32_t ReadU32LE(const uint8_t* p) {
  return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
         (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

int NumComponentsForType(const std::string& type) {
  if (type == "SCALAR")
    return 1;
  if (type == "VEC2")
    return 2;
  if (type == "VEC3")
    return 3;
  if (type == "VEC4")
    return 4;
  if (type == "MAT4")
    return 16;
  return 0;
}

int ComponentByteSize(int componentType) {
  switch (componentType) {
    case kCompUnsignedByte:
      return 1;
    case kCompUnsignedShort:
      return 2;
    case kCompUnsignedInt:
    case kCompFloat:
      return 4;
    default:
      return 0;
  }
}

struct AccessorView {
  const uint8_t* ptr = nullptr;
  size_t count = 0;
  size_t stride = 0;
  int componentType = 0;
  int numComponents = 0;
};

bool ResolveAccessor(const JsonNode& root, const std::vector<uint8_t>& binChunk, int accessorIdx,
                     AccessorView& outView, std::string* outError) {
  const JsonNode* accessors = root.Get("accessors");
  const JsonNode* bufferViews = root.Get("bufferViews");
  if (!accessors || !accessors->arrayVal.size() || !bufferViews) {
    if (outError)
      *outError = "Missing accessors or bufferViews";
    return false;
  }
  if (accessorIdx < 0 || static_cast<size_t>(accessorIdx) >= accessors->arrayVal.size()) {
    if (outError)
      *outError = "Accessor index out of range";
    return false;
  }

  const JsonNode& acc = accessors->arrayVal[static_cast<size_t>(accessorIdx)];
  const int bvIdx = static_cast<int>(acc.GetInt("bufferView", -1));
  if (bvIdx < 0 || static_cast<size_t>(bvIdx) >= bufferViews->arrayVal.size()) {
    if (outError)
      *outError = "Accessor missing valid bufferView";
    return false;
  }

  const JsonNode& bv = bufferViews->arrayVal[static_cast<size_t>(bvIdx)];
  const size_t accOffset = static_cast<size_t>(std::max<int64_t>(0, acc.GetInt("byteOffset", 0)));
  const size_t bvOffset = static_cast<size_t>(std::max<int64_t>(0, bv.GetInt("byteOffset", 0)));
  const size_t bvLength = static_cast<size_t>(std::max<int64_t>(0, bv.GetInt("byteLength", 0)));
  const size_t count = static_cast<size_t>(std::max<int64_t>(0, acc.GetInt("count", 0)));
  const int compType = static_cast<int>(acc.GetInt("componentType", 0));
  const int numComp = NumComponentsForType(acc.GetString("type"));
  const int compBytes = ComponentByteSize(compType);

  if (numComp == 0 || compBytes == 0) {
    if (outError)
      *outError = "Unsupported accessor type/componentType";
    return false;
  }

  const size_t elemSize = static_cast<size_t>(numComp * compBytes);
  const size_t stride =
      bv.Get("byteStride") ? static_cast<size_t>(bv.GetInt("byteStride", 0)) : elemSize;
  if (stride < elemSize || bvOffset + bvLength > binChunk.size()) {
    if (outError)
      *outError = "BufferView exceeds GLB BIN chunk bounds";
    return false;
  }
  if (count > 0 && accOffset + (count - 1) * stride + elemSize > bvLength) {
    if (outError)
      *outError = "Accessor exceeds BufferView bounds";
    return false;
  }

  outView.ptr = binChunk.data() + bvOffset + accOffset;
  outView.count = count;
  outView.stride = stride;
  outView.componentType = compType;
  outView.numComponents = numComp;
  return true;
}

float ReadFloat(const uint8_t* p) {
  float v = 0.0f;
  std::memcpy(&v, p, sizeof(float));
  return v;
}

uint16_t ReadU16LE(const uint8_t* p) {
  return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

void ComputeFallbackTangents(GltfPrimitive& prim) {
  const size_t n = prim.positions.size();
  prim.tangents.assign(n, Vector3(1, 0, 0));
  prim.bitangents.assign(n, Vector3(0, 1, 0));
  for (size_t i = 0; i + 2 < prim.indices.size(); i += 3) {
    uint32_t i0 = prim.indices[i];
    uint32_t i1 = prim.indices[i + 1];
    uint32_t i2 = prim.indices[i + 2];
    if (i0 >= n || i1 >= n || i2 >= n)
      continue;
    Vector3 e1 = prim.positions[i1] - prim.positions[i0];
    Vector3 e2 = prim.positions[i2] - prim.positions[i0];
    Vector3 uv1 = prim.texcoords[i1] - prim.texcoords[i0];
    Vector3 uv2 = prim.texcoords[i2] - prim.texcoords[i0];
    float cp = uv1.coords[1] * uv2.coords[0] - uv1.coords[0] * uv2.coords[1];
    if (std::fabs(cp) < 1e-10f)
      continue;
    float mul = 1.0f / cp;
    Vector3 t = (e1 * -uv2.coords[1] + e2 * uv1.coords[1]) * mul;
    Vector3 b = (e1 * -uv2.coords[0] + e2 * uv1.coords[0]) * mul;
    t.Normalize();
    b.Normalize();
    for (uint32_t idx : {i0, i1, i2}) {
      prim.tangents[idx] = t;
      Vector3 cpVec = prim.normals[idx].GetCrossProduct(t);
      prim.bitangents[idx] = cpVec.GetDotProduct(b) > 0.0f ? -b : b;
    }
  }
}

}  // namespace

bool LoadGlbModel(const std::string& filename, GltfModel& outModel, std::string* outError) {
  outModel = GltfModel{};

  std::ifstream file(filename, std::ios::binary | std::ios::ate);
  if (!file.is_open()) {
    if (outError)
      *outError = "Cannot open GLB file: " + filename;
    return false;
  }

  const std::streamsize fileSize = file.tellg();
  if (fileSize < 12) {
    if (outError)
      *outError = "GLB file too small";
    return false;
  }
  file.seekg(0, std::ios::beg);
  std::vector<uint8_t> raw(static_cast<size_t>(fileSize));
  if (!file.read(reinterpret_cast<char*>(raw.data()), fileSize)) {
    if (outError)
      *outError = "Failed reading GLB file";
    return false;
  }

  if (ReadU32LE(raw.data()) != kGlbMagic) {
    if (outError)
      *outError = "Invalid GLB magic";
    return false;
  }
  const uint32_t version = ReadU32LE(raw.data() + 4);
  const uint32_t totalLen = ReadU32LE(raw.data() + 8);
  if (version != 2 || totalLen > raw.size()) {
    if (outError)
      *outError = "Unsupported GLB version or truncated file";
    return false;
  }

  std::string jsonStr;
  std::vector<uint8_t> binChunk;
  size_t offset = 12;
  while (offset + 8 <= totalLen) {
    const uint32_t chunkLen = ReadU32LE(raw.data() + offset);
    const uint32_t chunkType = ReadU32LE(raw.data() + offset + 4);
    offset += 8;
    if (offset + chunkLen > totalLen) {
      if (outError)
        *outError = "Truncated GLB chunk";
      return false;
    }
    if (chunkType == kChunkJson && jsonStr.empty()) {
      jsonStr.assign(reinterpret_cast<const char*>(raw.data() + offset), chunkLen);
    } else if (chunkType == kChunkBin && binChunk.empty()) {
      binChunk.assign(raw.data() + offset, raw.data() + offset + chunkLen);
    }
    offset += chunkLen;
  }

  if (jsonStr.empty()) {
    if (outError)
      *outError = "GLB missing JSON chunk";
    return false;
  }

  JsonNode root;
  JsonParser parser(jsonStr);
  if (!parser.Parse(root, outError))
    return false;

  // Skin
  const JsonNode* nodesNode = root.Get("nodes");
  const JsonNode* skinsNode = root.Get("skins");
  if (skinsNode && !skinsNode->arrayVal.empty() && nodesNode) {
    const JsonNode& skin0 = skinsNode->arrayVal[0];
    const JsonNode* jointsArr = skin0.Get("joints");
    if (jointsArr) {
      for (const auto& jIdxNode : jointsArr->arrayVal) {
        const size_t nIdx = static_cast<size_t>(std::llround(jIdxNode.numVal));
        if (nIdx < nodesNode->arrayVal.size()) {
          outModel.skin.jointNames.push_back(nodesNode->arrayVal[nIdx].GetString("name"));
        }
      }
    }
    if (skin0.Get("inverseBindMatrices")) {
      AccessorView ibmView;
      int ibmAccIdx = static_cast<int>(skin0.GetInt("inverseBindMatrices", -1));
      if (!ResolveAccessor(root, binChunk, ibmAccIdx, ibmView, outError) ||
          ibmView.componentType != kCompFloat || ibmView.numComponents != 16) {
        if (outError && outError->empty())
          *outError = "Invalid inverseBindMatrices accessor";
        return false;
      }
      outModel.skin.inverseBindMatrices.resize(ibmView.count);
      for (size_t i = 0; i < ibmView.count; ++i) {
        const uint8_t* src = ibmView.ptr + i * ibmView.stride;
        Matrix4& mat = outModel.skin.inverseBindMatrices[i];
        // glTF stores column-major matrices; blunted::Matrix4 stores row-major elements.
        for (int col = 0; col < 4; ++col) {
          for (int row = 0; row < 4; ++row) {
            mat.elements[row * 4 + col] = ReadFloat(src + (col * 4 + row) * 4);
          }
        }
      }
    }
  }

  const JsonNode* materialsNode = root.Get("materials");
  const JsonNode* meshesNode = root.Get("meshes");
  if (!meshesNode || meshesNode->arrayVal.empty()) {
    if (outError)
      *outError = "GLB missing meshes";
    return false;
  }

  const JsonNode* primsNode = meshesNode->arrayVal[0].Get("primitives");
  if (!primsNode || primsNode->arrayVal.empty()) {
    if (outError)
      *outError = "GLB mesh[0] missing primitives";
    return false;
  }

  for (const JsonNode& primNode : primsNode->arrayVal) {
    GltfPrimitive prim;
    const int matIdx = static_cast<int>(primNode.GetInt("material", -1));
    if (materialsNode && matIdx >= 0 && static_cast<size_t>(matIdx) < materialsNode->arrayVal.size()) {
      const JsonNode& mat = materialsNode->arrayVal[static_cast<size_t>(matIdx)];
      prim.materialName = mat.GetString("name");
      if (const JsonNode* extras = mat.Get("extras")) {
        prim.diffuseTexture = extras->GetString("diffuseTexture");
        prim.normalTexture = extras->GetString("normalTexture");
        prim.shininess = static_cast<float>(extras->GetDouble("shininess", 0.1));
        prim.specularAmount = static_cast<float>(extras->GetDouble("specularAmount", 0.04));
      }
    }

    const JsonNode* attrs = primNode.Get("attributes");
    if (!attrs || !attrs->Get("POSITION")) {
      if (outError)
        *outError = "Primitive missing POSITION attribute";
      return false;
    }

    AccessorView posView;
    if (!ResolveAccessor(root, binChunk, static_cast<int>(attrs->GetInt("POSITION", -1)), posView,
                         outError) ||
        posView.componentType != kCompFloat || posView.numComponents != 3) {
      return false;
    }
    const size_t vcount = posView.count;
    prim.positions.resize(vcount);
    for (size_t i = 0; i < vcount; ++i) {
      const uint8_t* p = posView.ptr + i * posView.stride;
      prim.positions[i].Set(ReadFloat(p), ReadFloat(p + 4), ReadFloat(p + 8));
    }

    prim.normals.assign(vcount, Vector3(0, 0, 1));
    if (attrs->Get("NORMAL")) {
      AccessorView nView;
      if (!ResolveAccessor(root, binChunk, static_cast<int>(attrs->GetInt("NORMAL", -1)), nView,
                           outError) ||
          nView.componentType != kCompFloat || nView.numComponents != 3 || nView.count != vcount) {
        return false;
      }
      for (size_t i = 0; i < vcount; ++i) {
        const uint8_t* p = nView.ptr + i * nView.stride;
        prim.normals[i].Set(ReadFloat(p), ReadFloat(p + 4), ReadFloat(p + 8));
      }
    }

    prim.texcoords.assign(vcount, Vector3(0, 0, 0));
    if (attrs->Get("TEXCOORD_0")) {
      AccessorView uvView;
      if (!ResolveAccessor(root, binChunk, static_cast<int>(attrs->GetInt("TEXCOORD_0", -1)),
                           uvView, outError) ||
          uvView.componentType != kCompFloat || uvView.numComponents != 2 ||
          uvView.count != vcount) {
        return false;
      }
      for (size_t i = 0; i < vcount; ++i) {
        const uint8_t* p = uvView.ptr + i * uvView.stride;
        prim.texcoords[i].Set(ReadFloat(p), ReadFloat(p + 4), 0.0f);
      }
    }

    // Indices first so fallback tangents can use triangles if needed.
    if (primNode.Get("indices")) {
      AccessorView idxView;
      if (!ResolveAccessor(root, binChunk, static_cast<int>(primNode.GetInt("indices", -1)),
                           idxView, outError) ||
          idxView.numComponents != 1) {
        return false;
      }
      prim.indices.resize(idxView.count);
      for (size_t i = 0; i < idxView.count; ++i) {
        const uint8_t* p = idxView.ptr + i * idxView.stride;
        if (idxView.componentType == kCompUnsignedShort)
          prim.indices[i] = ReadU16LE(p);
        else if (idxView.componentType == kCompUnsignedInt)
          prim.indices[i] = ReadU32LE(p);
        else if (idxView.componentType == kCompUnsignedByte)
          prim.indices[i] = p[0];
        else {
          if (outError)
            *outError = "Unsupported index componentType";
          return false;
        }
      }
    } else {
      prim.indices.resize(vcount);
      for (size_t i = 0; i < vcount; ++i)
        prim.indices[i] = static_cast<uint32_t>(i);
    }

    if (attrs->Get("TANGENT")) {
      AccessorView tanView;
      if (!ResolveAccessor(root, binChunk, static_cast<int>(attrs->GetInt("TANGENT", -1)), tanView,
                           outError) ||
          tanView.componentType != kCompFloat || tanView.numComponents != 4 ||
          tanView.count != vcount) {
        return false;
      }
      prim.tangents.resize(vcount);
      prim.bitangents.resize(vcount);
      for (size_t i = 0; i < vcount; ++i) {
        const uint8_t* p = tanView.ptr + i * tanView.stride;
        Vector3 t(ReadFloat(p), ReadFloat(p + 4), ReadFloat(p + 8));
        float w = ReadFloat(p + 12);
        prim.tangents[i] = t;
        prim.bitangents[i] = prim.normals[i].GetCrossProduct(t) * w;
      }
    } else {
      ComputeFallbackTangents(prim);
    }

    prim.joints.assign(vcount, std::array<uint8_t, 4>{0, 0, 0, 0});
    if (attrs->Get("JOINTS_0")) {
      AccessorView jView;
      if (!ResolveAccessor(root, binChunk, static_cast<int>(attrs->GetInt("JOINTS_0", -1)), jView,
                           outError) ||
          jView.numComponents != 4 || jView.count != vcount) {
        return false;
      }
      for (size_t i = 0; i < vcount; ++i) {
        const uint8_t* p = jView.ptr + i * jView.stride;
        if (jView.componentType == kCompUnsignedByte) {
          prim.joints[i] = {p[0], p[1], p[2], p[3]};
        } else if (jView.componentType == kCompUnsignedShort) {
          prim.joints[i] = {static_cast<uint8_t>(ReadU16LE(p)),
                            static_cast<uint8_t>(ReadU16LE(p + 2)),
                            static_cast<uint8_t>(ReadU16LE(p + 4)),
                            static_cast<uint8_t>(ReadU16LE(p + 6))};
        } else {
          if (outError)
            *outError = "Unsupported JOINTS_0 componentType";
          return false;
        }
      }
    }

    prim.weights.assign(vcount, std::array<float, 4>{1.0f, 0.0f, 0.0f, 0.0f});
    if (attrs->Get("WEIGHTS_0")) {
      AccessorView wView;
      if (!ResolveAccessor(root, binChunk, static_cast<int>(attrs->GetInt("WEIGHTS_0", -1)),
                           wView, outError) ||
          wView.componentType != kCompFloat || wView.numComponents != 4 ||
          wView.count != vcount) {
        return false;
      }
      for (size_t i = 0; i < vcount; ++i) {
        const uint8_t* p = wView.ptr + i * wView.stride;
        prim.weights[i] = {ReadFloat(p), ReadFloat(p + 4), ReadFloat(p + 8), ReadFloat(p + 12)};
      }
    }

    outModel.primitives.push_back(std::move(prim));
  }

  return true;
}

const GltfModel* GetCachedGlbModel(const std::string& filename) {
  static std::mutex cacheMutex;
  static std::map<std::string, std::unique_ptr<GltfModel>> cache;
  std::lock_guard<std::mutex> lock(cacheMutex);
  auto it = cache.find(filename);
  if (it != cache.end())
    return it->second.get();

  auto model = std::make_unique<GltfModel>();
  if (!LoadGlbModel(filename, *model, nullptr))
    return nullptr;
  const GltfModel* ptr = model.get();
  cache[filename] = std::move(model);
  return ptr;
}

void GltfGeometryLoader::Load(const std::string& filename,
                              boost::intrusive_ptr<Resource<GeometryData>> resource) {
  if (filename.find("fullbody") != std::string::npos ||
      filename.find("hair") != std::string::npos) {
    std::string asePath = filename;
    const size_t pos = asePath.rfind(".glb");
    if (pos != std::string::npos) {
      asePath.replace(pos, 4, ".ase");
      ASELoader fallback;
      fallback.Load(asePath, resource);
      return;
    }
  }

  cgltf_options options = {};
  cgltf_data* data = nullptr;
  if (cgltf_parse_file(&options, filename.c_str(), &data) != cgltf_result_success ||
      cgltf_load_buffers(&options, data, filename.c_str()) != cgltf_result_success) {
    if (data) cgltf_free(data);
    Log(e_FatalError, "GltfGeometryLoader", "Load", "cgltf failed to load GLB: " + filename);
    return;
  }

  for (cgltf_size mi = 0; mi < data->meshes_count; ++mi) {
    const cgltf_mesh& mesh = data->meshes[mi];
    for (cgltf_size pi = 0; pi < mesh.primitives_count; ++pi) {
      const cgltf_primitive& prim = mesh.primitives[pi];
      const cgltf_accessor* posAcc = nullptr;
      const cgltf_accessor* nrmAcc = nullptr;
      const cgltf_accessor* uvAcc = nullptr;
      for (cgltf_size ai = 0; ai < prim.attributes_count; ++ai) {
        if (prim.attributes[ai].type == cgltf_attribute_type_position) posAcc = prim.attributes[ai].data;
        else if (prim.attributes[ai].type == cgltf_attribute_type_normal) nrmAcc = prim.attributes[ai].data;
        else if (prim.attributes[ai].type == cgltf_attribute_type_texcoord) uvAcc = prim.attributes[ai].data;
      }
      if (!posAcc) continue;
      const size_t elemCount = prim.indices ? prim.indices->count : posAcc->count;
      float* raw = new float[elemCount * 15];
      for (size_t i = 0; i < elemCount; ++i) {
        const cgltf_size vi = prim.indices ? cgltf_accessor_read_index(prim.indices, i) : i;
        float p[3] = {0, 0, 0}, n[3] = {0, 0, 1}, u[2] = {0, 0};
        cgltf_accessor_read_float(posAcc, vi, p, 3);
        if (nrmAcc) cgltf_accessor_read_float(nrmAcc, vi, n, 3);
        if (uvAcc) cgltf_accessor_read_float(uvAcc, vi, u, 2);
        float* dst = raw + i * 15;
        dst[0] = p[0]; dst[1] = p[1]; dst[2] = p[2];
        dst[3] = n[0]; dst[4] = n[1]; dst[5] = n[2];
        dst[6] = u[0]; dst[7] = u[1]; dst[8] = 0.0f;
        dst[9] = 1.0f; dst[10] = 0.0f; dst[11] = 0.0f;
        dst[12] = 0.0f; dst[13] = 1.0f; dst[14] = 0.0f;
      }
      Material mat;
      std::vector<unsigned int> indices;
      resource->GetResource()->AddTriangleMesh(mat, raw, static_cast<int>(elemCount * 15), indices);
    }
  }
  cgltf_free(data);
}

}  // namespace blunted
