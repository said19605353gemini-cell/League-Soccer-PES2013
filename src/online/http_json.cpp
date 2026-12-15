#include "http_json.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <mutex>
#include <sstream>

#ifdef GF_USE_CURL
#include <curl/curl.h>
#elif defined(__EMSCRIPTEN__)
#include <emscripten/fetch.h>
#elif defined(__APPLE__)
namespace online {
bool AppleHttpRequest(const std::string& method, const std::string& url, const std::string& body,
                      const std::string& bearerToken, std::string& outResponse, int& outStatusCode,
                      std::string& outError);
}  // namespace online
#elif defined(__ANDROID__)
#include <SDL3/SDL_system.h>
#include <jni.h>
#elif defined(_WIN32)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
// clang-format off
#include <windows.h>
#include <winhttp.h>
// clang-format on
#endif

namespace online {

namespace {

class JsonParser {
public:
  explicit JsonParser(const std::string& src) : s_(src) {}

  bool Parse(JsonValue& out, std::string* err) {
    SkipWs();
    if (!ParseValue(out, err)) {
      return false;
    }
    SkipWs();
    if (pos_ != s_.size()) {
      SetErr(err, "Trailing characters after JSON root");
      return false;
    }
    return true;
  }

private:
  const std::string& s_;
  size_t pos_ = 0;

  static void SetErr(std::string* err, const std::string& msg) {
    if (err) {
      *err = msg;
    }
  }

  void SkipWs() {
    while (pos_ < s_.size() &&
           (s_[pos_] == ' ' || s_[pos_] == '\t' || s_[pos_] == '\r' || s_[pos_] == '\n')) {
      ++pos_;
    }
  }

  bool ParseValue(JsonValue& out, std::string* err) {
    SkipWs();
    if (pos_ >= s_.size()) {
      SetErr(err, "Unexpected end of JSON");
      return false;
    }
    const char c = s_[pos_];
    if (c == '{')
      return ParseObject(out, err);
    if (c == '[')
      return ParseArray(out, err);
    if (c == '"') {
      out = JsonValue::MakeString("");
      return ParseString(out.strVal, err);
    }
    if (c == 't' && s_.compare(pos_, 4, "true") == 0) {
      pos_ += 4;
      out = JsonValue::MakeBool(true);
      return true;
    }
    if (c == 'f' && s_.compare(pos_, 5, "false") == 0) {
      pos_ += 5;
      out = JsonValue::MakeBool(false);
      return true;
    }
    if (c == 'n' && s_.compare(pos_, 4, "null") == 0) {
      pos_ += 4;
      out = JsonValue::MakeNull();
      return true;
    }
    if (c == '-' || (c >= '0' && c <= '9')) {
      return ParseNumber(out, err);
    }
    SetErr(err, std::string("Unexpected JSON token: ") + c);
    return false;
  }

  static void AppendUtf8(uint32_t cp, std::string& dst) {
    if (cp <= 0x7F) {
      dst.push_back(static_cast<char>(cp));
    } else if (cp <= 0x7FF) {
      dst.push_back(static_cast<char>(0xC0 | ((cp >> 6) & 0x1F)));
      dst.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else if (cp <= 0xFFFF) {
      dst.push_back(static_cast<char>(0xE0 | ((cp >> 12) & 0x0F)));
      dst.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      dst.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    } else {
      dst.push_back(static_cast<char>(0xF0 | ((cp >> 18) & 0x07)));
      dst.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
      dst.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
      dst.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
    }
  }

  bool ParseHex4(uint32_t& outHex) {
    if (pos_ + 4 > s_.size())
      return false;
    uint32_t val = 0;
    for (int i = 0; i < 4; ++i) {
      char c = s_[pos_++];
      val <<= 4;
      if (c >= '0' && c <= '9')
        val |= static_cast<uint32_t>(c - '0');
      else if (c >= 'a' && c <= 'f')
        val |= static_cast<uint32_t>(10 + c - 'a');
      else if (c >= 'A' && c <= 'F')
        val |= static_cast<uint32_t>(10 + c - 'A');
      else
        return false;
    }
    outHex = val;
    return true;
  }

  bool ParseString(std::string& outStr, std::string* err) {
    if (pos_ >= s_.size() || s_[pos_] != '"') {
      SetErr(err, "Expected opening quote");
      return false;
    }
    ++pos_;
    outStr.clear();
    while (pos_ < s_.size()) {
      char c = s_[pos_++];
      if (c == '"')
        return true;
      if (c == '\\') {
        if (pos_ >= s_.size()) {
          SetErr(err, "Unterminated escape");
          return false;
        }
        char esc = s_[pos_++];
        switch (esc) {
          case '"': outStr.push_back('"'); break;
          case '\\': outStr.push_back('\\'); break;
          case '/': outStr.push_back('/'); break;
          case 'b': outStr.push_back('\b'); break;
          case 'f': outStr.push_back('\f'); break;
          case 'n': outStr.push_back('\n'); break;
          case 'r': outStr.push_back('\r'); break;
          case 't': outStr.push_back('\t'); break;
          case 'u': {
            uint32_t cp = 0;
            if (!ParseHex4(cp)) {
              SetErr(err, "Invalid \\u escape");
              return false;
            }
            if (cp >= 0xD800 && cp <= 0xDBFF && pos_ + 2 <= s_.size() &&
                s_[pos_] == '\\' && s_[pos_ + 1] == 'u') {
              pos_ += 2;
              uint32_t low = 0;
              if (!ParseHex4(low)) {
                SetErr(err, "Invalid surrogate pair");
                return false;
              }
              if (low >= 0xDC00 && low <= 0xDFFF) {
                cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
              }
            }
            AppendUtf8(cp, outStr);
            break;
          }
          default:
            SetErr(err, "Invalid escape sequence");
            return false;
        }
      } else {
        outStr.push_back(c);
      }
    }
    SetErr(err, "Unterminated JSON string");
    return false;
  }

  bool ParseNumber(JsonValue& out, std::string* err) {
    const size_t start = pos_;
    if (s_[pos_] == '-')
      ++pos_;
    while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_])))
      ++pos_;
    if (pos_ < s_.size() && s_[pos_] == '.') {
      ++pos_;
      while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_])))
        ++pos_;
    }
    if (pos_ < s_.size() && (s_[pos_] == 'e' || s_[pos_] == 'E')) {
      ++pos_;
      if (pos_ < s_.size() && (s_[pos_] == '+' || s_[pos_] == '-'))
        ++pos_;
      while (pos_ < s_.size() && std::isdigit(static_cast<unsigned char>(s_[pos_])))
        ++pos_;
    }
    const std::string sub = s_.substr(start, pos_ - start);
    char* endPtr = nullptr;
    const double val = std::strtod(sub.c_str(), &endPtr);
    if (endPtr != sub.c_str() + sub.size()) {
      SetErr(err, "Invalid JSON number: " + sub);
      return false;
    }
    out = JsonValue::MakeNumber(val);
    return true;
  }

  bool ParseArray(JsonValue& out, std::string* err) {
    ++pos_;  // '['
    out = JsonValue::MakeArray();
    SkipWs();
    if (pos_ < s_.size() && s_[pos_] == ']') {
      ++pos_;
      return true;
    }
    while (pos_ < s_.size()) {
      JsonValue elem;
      if (!ParseValue(elem, err))
        return false;
      out.arrayVal.push_back(std::move(elem));
      SkipWs();
      if (pos_ < s_.size() && s_[pos_] == ',') {
        ++pos_;
        continue;
      }
      if (pos_ < s_.size() && s_[pos_] == ']') {
        ++pos_;
        return true;
      }
      SetErr(err, "Expected ',' or ']' in array");
      return false;
    }
    SetErr(err, "Unterminated array");
    return false;
  }

  bool ParseObject(JsonValue& out, std::string* err) {
    ++pos_;  // '{'
    out = JsonValue::MakeObject();
    SkipWs();
    if (pos_ < s_.size() && s_[pos_] == '}') {
      ++pos_;
      return true;
    }
    while (pos_ < s_.size()) {
      SkipWs();
      std::string key;
      if (!ParseString(key, err))
        return false;
      SkipWs();
      if (pos_ >= s_.size() || s_[pos_] != ':') {
        SetErr(err, "Expected ':' in object");
        return false;
      }
      ++pos_;
      JsonValue val;
      if (!ParseValue(val, err))
        return false;
      out.objectVal[std::move(key)] = std::move(val);
      SkipWs();
      if (pos_ < s_.size() && s_[pos_] == ',') {
        ++pos_;
        continue;
      }
      if (pos_ < s_.size() && s_[pos_] == '}') {
        ++pos_;
        return true;
      }
      SetErr(err, "Expected ',' or '}' in object");
      return false;
    }
    SetErr(err, "Unterminated object");
    return false;
  }
};

}  // namespace

const JsonValue* JsonValue::Get(const std::string& key) const {
  if (type != Type::Object)
    return nullptr;
  auto it = objectVal.find(key);
  return it != objectVal.end() ? &it->second : nullptr;
}

std::string JsonValue::GetString(const std::string& key, const std::string& def) const {
  const JsonValue* v = Get(key);
  if (!v)
    return def;
  if (v->type == Type::String)
    return v->strVal;
  return def;
}

int64_t JsonValue::GetInt(const std::string& key, int64_t def) const {
  const JsonValue* v = Get(key);
  if (!v)
    return def;
  if (v->type == Type::Number)
    return static_cast<int64_t>(std::llround(v->numVal));
  if (v->type == Type::String && !v->strVal.empty())
    return std::strtoll(v->strVal.c_str(), nullptr, 10);
  return def;
}

bool JsonValue::GetBool(const std::string& key, bool def) const {
  const JsonValue* v = Get(key);
  if (!v)
    return def;
  if (v->type == Type::Bool)
    return v->boolVal;
  return def;
}

bool ParseJson(const std::string& text, JsonValue& outValue, std::string* outError) {
  JsonParser parser(text);
  return parser.Parse(outValue, outError);
}

std::string EscapeJsonString(const std::string& s) {
  std::string out;
  out.reserve(s.size() + 8);
  for (unsigned char c : s) {
    switch (c) {
      case '"': out += "\\\""; break;
      case '\\': out += "\\\\"; break;
      case '\b': out += "\\b"; break;
      case '\f': out += "\\f"; break;
      case '\n': out += "\\n"; break;
      case '\r': out += "\\r"; break;
      case '\t': out += "\\t"; break;
      default:
        if (c < 0x20) {
          char buf[8];
          std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
          out += buf;
        } else {
          out.push_back(static_cast<char>(c));
        }
        break;
    }
  }
  return out;
}

std::string SerializeJson(const JsonValue& value) {
  switch (value.type) {
    case JsonValue::Type::Null:
      return "null";
    case JsonValue::Type::Bool:
      return value.boolVal ? "true" : "false";
    case JsonValue::Type::Number: {
      if (std::isfinite(value.numVal) &&
          std::floor(value.numVal) == value.numVal &&
          std::fabs(value.numVal) < 9.0e15) {
        return std::to_string(static_cast<int64_t>(value.numVal));
      }
      std::ostringstream oss;
      oss << value.numVal;
      return oss.str();
    }
    case JsonValue::Type::String:
      return "\"" + EscapeJsonString(value.strVal) + "\"";
    case JsonValue::Type::Array: {
      std::string out = "[";
      for (size_t i = 0; i < value.arrayVal.size(); ++i) {
        if (i > 0)
          out.push_back(',');
        out += SerializeJson(value.arrayVal[i]);
      }
      out.push_back(']');
      return out;
    }
    case JsonValue::Type::Object: {
      std::string out = "{";
      bool first = true;
      for (const auto& kv : value.objectVal) {
        if (!first)
          out.push_back(',');
        first = false;
        out += "\"" + EscapeJsonString(kv.first) + "\":" + SerializeJson(kv.second);
      }
      out.push_back('}');
      return out;
    }
  }
  return "null";
}

namespace {

inline uint32_t Rotr(uint32_t x, uint32_t n) {
  return (x >> n) | (x << (32 - n));
}

}  // namespace

std::string Sha256Hex(const std::string& input) {
  static constexpr std::array<uint32_t, 64> kK = {
      0x428a2f98u, 0x71374491u, 0xb5c0fbcfu, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u,
      0xab1c5ed5u, 0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu,
      0x9bdc06a7u, 0xc19bf174u, 0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu,
      0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau, 0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u,
      0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u, 0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu,
      0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u, 0xa2bfe8a1u, 0xa81a664bu,
      0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u, 0x19a4c116u,
      0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
      0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u,
      0xc67178f2u};

  uint32_t state[8] = {0x6a09e667u, 0xbb67ae85u, 0x3c6ef372u, 0xa54ff53au,
                       0x510e527fu, 0x9b05688cu, 0x1f83d9abu, 0x5be0cd19u};

  std::vector<uint8_t> msg(input.begin(), input.end());
  const uint64_t bitLen = static_cast<uint64_t>(msg.size()) * 8ULL;
  msg.push_back(0x80);
  while ((msg.size() % 64) != 56) {
    msg.push_back(0x00);
  }
  for (int shift = 56; shift >= 0; shift -= 8) {
    msg.push_back(static_cast<uint8_t>((bitLen >> shift) & 0xFF));
  }

  for (size_t chunk = 0; chunk < msg.size(); chunk += 64) {
    uint32_t w[64];
    for (int i = 0; i < 16; ++i) {
      const size_t base = chunk + i * 4;
      w[i] = (static_cast<uint32_t>(msg[base]) << 24) |
             (static_cast<uint32_t>(msg[base + 1]) << 16) |
             (static_cast<uint32_t>(msg[base + 2]) << 8) |
             static_cast<uint32_t>(msg[base + 3]);
    }
    for (int i = 16; i < 64; ++i) {
      const uint32_t s0 = Rotr(w[i - 15], 7) ^ Rotr(w[i - 15], 18) ^ (w[i - 15] >> 3);
      const uint32_t s1 = Rotr(w[i - 2], 17) ^ Rotr(w[i - 2], 19) ^ (w[i - 2] >> 10);
      w[i] = w[i - 16] + s0 + w[i - 7] + s1;
    }

    uint32_t a = state[0];
    uint32_t b = state[1];
    uint32_t c = state[2];
    uint32_t d = state[3];
    uint32_t e = state[4];
    uint32_t f = state[5];
    uint32_t g = state[6];
    uint32_t h = state[7];

    for (int i = 0; i < 64; ++i) {
      const uint32_t S1 = Rotr(e, 6) ^ Rotr(e, 11) ^ Rotr(e, 25);
      const uint32_t ch = (e & f) ^ ((~e) & g);
      const uint32_t temp1 = h + S1 + ch + kK[i] + w[i];
      const uint32_t S0 = Rotr(a, 2) ^ Rotr(a, 13) ^ Rotr(a, 22);
      const uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
      const uint32_t temp2 = S0 + maj;

      h = g;
      g = f;
      f = e;
      e = d + temp1;
      d = c;
      c = b;
      b = a;
      a = temp1 + temp2;
    }

    state[0] += a;
    state[1] += b;
    state[2] += c;
    state[3] += d;
    state[4] += e;
    state[5] += f;
    state[6] += g;
    state[7] += h;
  }

  char hex[65];
  for (int i = 0; i < 8; ++i) {
    std::snprintf(hex + i * 8, 9, "%08x", state[i]);
  }
  hex[64] = '\0';
  return std::string(hex);
}

#ifdef GF_USE_CURL
namespace {

size_t CurlWriteCallback(void* contents, size_t size, size_t nmemb, void* userp) {
  const size_t total = size * nmemb;
  auto* dst = static_cast<std::string*>(userp);
  dst->append(static_cast<const char*>(contents), total);
  return total;
}

void EnsureCurlGlobalInit() {
  static std::once_flag once;
  std::call_once(once, []() { curl_global_init(CURL_GLOBAL_DEFAULT); });
}

const std::string& GetBundledCaCertPem(std::string& outPath) {
  static std::once_flag loadOnce;
  static std::string cachedPem;
  static std::string cachedPath;
  std::call_once(loadOnce, []() {
    for (const char* cand : {"certs/cacert.pem", "data/certs/cacert.pem"}) {
      std::ifstream in(cand, std::ios::binary | std::ios::ate);
      if (!in.is_open()) {
        continue;
      }
      const auto sz = in.tellg();
      if (sz <= 0) {
        continue;
      }
      in.seekg(0, std::ios::beg);
      std::string buf(static_cast<size_t>(sz), '\0');
      if (in.read(buf.data(), sz) && !buf.empty()) {
        cachedPem = std::move(buf);
        cachedPath = cand;
        break;
      }
    }
  });
  outPath = cachedPath;
  return cachedPem;
}

}  // namespace
#endif

#if !defined(GF_USE_CURL) && defined(__ANDROID__)
namespace {

bool ResolveAndroidHttpClient(JNIEnv* env, jclass& outCls, jmethodID& outMid,
                              std::string& outError) {
  static std::mutex s_jniMtx;
  static jclass s_cls = nullptr;
  static jmethodID s_requestMid = nullptr;

  std::lock_guard<std::mutex> lock(s_jniMtx);
  if (s_cls && s_requestMid) {
    outCls = s_cls;
    outMid = s_requestMid;
    return true;
  }

  jclass localCls = env->FindClass("com/leaguesoccer/game/AndroidHttpClient");
  if (!localCls) {
    if (env->ExceptionCheck()) {
      env->ExceptionClear();
    }
    jobject activity = static_cast<jobject>(SDL_GetAndroidActivity());
    if (!activity) {
      outError = "Android activity unavailable";
      return false;
    }
    jclass actCls = env->GetObjectClass(activity);
    jmethodID getClMid =
        actCls ? env->GetMethodID(actCls, "getClassLoader", "()Ljava/lang/ClassLoader;") : nullptr;
    if (env->ExceptionCheck()) {
      env->ExceptionClear();
      getClMid = nullptr;
    }
    jobject classLoader = getClMid ? env->CallObjectMethod(activity, getClMid) : nullptr;
    if (env->ExceptionCheck()) {
      env->ExceptionClear();
      classLoader = nullptr;
    }
    if (classLoader) {
      jclass clCls = env->FindClass("java/lang/ClassLoader");
      jmethodID loadClsMid =
          clCls ? env->GetMethodID(clCls, "loadClass", "(Ljava/lang/String;)Ljava/lang/Class;")
                : nullptr;
      if (env->ExceptionCheck()) {
        env->ExceptionClear();
        loadClsMid = nullptr;
      }
      if (loadClsMid) {
        jstring jName = env->NewStringUTF("com.leaguesoccer.game.AndroidHttpClient");
        if (jName) {
          localCls = static_cast<jclass>(env->CallObjectMethod(classLoader, loadClsMid, jName));
          if (env->ExceptionCheck()) {
            env->ExceptionClear();
            localCls = nullptr;
          }
          env->DeleteLocalRef(jName);
        }
      }
      if (clCls) {
        env->DeleteLocalRef(clCls);
      }
      env->DeleteLocalRef(classLoader);
    }
    if (actCls) {
      env->DeleteLocalRef(actCls);
    }
    env->DeleteLocalRef(activity);
  }

  if (!localCls) {
    outError = "AndroidHttpClient class not found";
    return false;
  }

  jmethodID mid = env->GetStaticMethodID(
      localCls, "request",
      "(Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;Ljava/lang/String;)[Ljava/lang/String;");
  if (!mid) {
    if (env->ExceptionCheck()) {
      env->ExceptionClear();
    }
    env->DeleteLocalRef(localCls);
    outError = "AndroidHttpClient.request method not found";
    return false;
  }

  jclass globalCls = static_cast<jclass>(env->NewGlobalRef(localCls));
  env->DeleteLocalRef(localCls);
  if (!globalCls) {
    outError = "Failed to retain global ref for AndroidHttpClient";
    return false;
  }

  s_cls = globalCls;
  s_requestMid = mid;
  outCls = s_cls;
  outMid = s_requestMid;
  return true;
}

}  // namespace
#endif

bool HttpRequest(const std::string& method, const std::string& url, const std::string& body,
                 const std::string& bearerToken, std::string& outResponse, int& outStatusCode,
                 std::string& outError) {
  outResponse.clear();
  outStatusCode = 0;
  outError.clear();

#ifdef GF_USE_CURL
  EnsureCurlGlobalInit();
  CURL* curl = curl_easy_init();
  if (!curl) {
    outError = "curl_easy_init failed";
    return false;
  }

  curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
  curl_easy_setopt(curl, CURLOPT_USERAGENT, "LeagueSoccer/0.7.0");
  curl_easy_setopt(curl, CURLOPT_FOLLOWLOCATION, 1L);
  curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 8000L);
  curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, 8000L);
  curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, &CurlWriteCallback);
  curl_easy_setopt(curl, CURLOPT_WRITEDATA, &outResponse);
#ifdef __ANDROID__
  {
    std::string caPath;
    const std::string& caPem = GetBundledCaCertPem(caPath);
    if (!caPem.empty()) {
#if defined(LIBCURL_VERSION_NUM) && (LIBCURL_VERSION_NUM >= 0x074D00)
      curl_blob blob{};
      blob.data = const_cast<char*>(caPem.data());
      blob.len = caPem.size();
      blob.flags = CURL_BLOB_NOCOPY;
      curl_easy_setopt(curl, CURLOPT_CAINFO_BLOB, &blob);
#else
      if (!caPath.empty()) {
        curl_easy_setopt(curl, CURLOPT_CAINFO, caPath.c_str());
      }
#endif
    }
  }
#endif

  if (method == "GET") {
    curl_easy_setopt(curl, CURLOPT_HTTPGET, 1L);
  } else if (method == "POST") {
    curl_easy_setopt(curl, CURLOPT_POST, 1L);
  } else {
    curl_easy_setopt(curl, CURLOPT_CUSTOMREQUEST, method.c_str());
  }

  struct curl_slist* headers = nullptr;
  headers = curl_slist_append(headers, "Content-Type: application/json");
  headers = curl_slist_append(headers, "Accept: application/json");
  if (!bearerToken.empty()) {
    const std::string authHeader = "Authorization: Bearer " + bearerToken;
    headers = curl_slist_append(headers, authHeader.c_str());
  }
  curl_easy_setopt(curl, CURLOPT_HTTPHEADER, headers);

  if (!body.empty() || method == "POST" || method == "PATCH" || method == "PUT") {
    curl_easy_setopt(curl, CURLOPT_POSTFIELDS, body.data());
    curl_easy_setopt(curl, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
  }

  const CURLcode res = curl_easy_perform(curl);
  if (res != CURLE_OK) {
    outError = std::string("libcurl error: ") + curl_easy_strerror(res);
    curl_slist_free_all(headers);
    curl_easy_cleanup(curl);
    return false;
  }

  long httpCode = 0;
  curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &httpCode);
  outStatusCode = static_cast<int>(httpCode);

  curl_slist_free_all(headers);
  curl_easy_cleanup(curl);
  return true;
#elif defined(__EMSCRIPTEN__)
  emscripten_fetch_attr_t attr;
  emscripten_fetch_attr_init(&attr);
  std::strncpy(attr.requestMethod, method.c_str(), sizeof(attr.requestMethod) - 1);
  attr.requestMethod[sizeof(attr.requestMethod) - 1] = '\0';
  attr.attributes = EMSCRIPTEN_FETCH_LOAD_TO_MEMORY | EMSCRIPTEN_FETCH_SYNCHRONOUS;
  attr.timeoutMSecs = 8000;

  std::string authHeader;
  const char* reqHeaders[8] = {"Content-Type", "application/json", "Accept", "application/json",
                               nullptr, nullptr, nullptr, nullptr};
  if (!bearerToken.empty()) {
    authHeader = "Bearer " + bearerToken;
    reqHeaders[4] = "Authorization";
    reqHeaders[5] = authHeader.c_str();
  }
  attr.requestHeaders = reqHeaders;

  if (!body.empty() || method == "POST" || method == "PATCH" || method == "PUT") {
    attr.requestData = body.data();
    attr.requestDataSize = body.size();
  }

  emscripten_fetch_t* fetch = emscripten_fetch(&attr, url.c_str());
  if (!fetch) {
    outError = "emscripten_fetch failed to start";
    return false;
  }

  outStatusCode = static_cast<int>(fetch->status);
  if (fetch->numBytes > 0 && fetch->data) {
    outResponse.assign(fetch->data, static_cast<size_t>(fetch->numBytes));
  }
  const unsigned short statusCopy = fetch->status;
  emscripten_fetch_close(fetch);

  if (statusCopy == 0) {
    outError = "emscripten_fetch network/CORS error";
    return false;
  }
  return true;
#elif defined(__APPLE__)
  return AppleHttpRequest(method, url, body, bearerToken, outResponse, outStatusCode, outError);
#elif defined(__ANDROID__)
  auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
  if (!env) {
    outError = "Android JNIEnv unavailable";
    return false;
  }
  jclass cls = nullptr;
  jmethodID mid = nullptr;
  if (!ResolveAndroidHttpClient(env, cls, mid, outError)) {
    return false;
  }
  jstring jMethod = env->NewStringUTF(method.c_str());
  jstring jUrl = env->NewStringUTF(url.c_str());
  jstring jBody = env->NewStringUTF(body.c_str());
  jstring jToken = env->NewStringUTF(bearerToken.c_str());
  auto jArr = static_cast<jobjectArray>(
      env->CallStaticObjectMethod(cls, mid, jMethod, jUrl, jBody, jToken));
  if (jMethod)
    env->DeleteLocalRef(jMethod);
  if (jUrl)
    env->DeleteLocalRef(jUrl);
  if (jBody)
    env->DeleteLocalRef(jBody);
  if (jToken)
    env->DeleteLocalRef(jToken);
  if (env->ExceptionCheck() || !jArr || env->GetArrayLength(jArr) < 3) {
    if (env->ExceptionCheck())
      env->ExceptionClear();
    if (jArr)
      env->DeleteLocalRef(jArr);
    outError = "AndroidHttpClient.request threw exception";
    return false;
  }
  auto extractStr = [&](jsize idx) -> std::string {
    auto js = static_cast<jstring>(env->GetObjectArrayElement(jArr, idx));
    if (!js)
      return "";
    const char* utf = env->GetStringUTFChars(js, nullptr);
    std::string res = utf ? utf : "";
    if (utf)
      env->ReleaseStringUTFChars(js, utf);
    env->DeleteLocalRef(js);
    return res;
  };
  const std::string statusStr = extractStr(0);
  outResponse = extractStr(1);
  outError = extractStr(2);
  env->DeleteLocalRef(jArr);
  outStatusCode = std::atoi(statusStr.c_str());
  return outError.empty() && outStatusCode > 0;
#elif !defined(_WIN32)
  (void)method;
  (void)url;
  (void)body;
  (void)bearerToken;
  outError = "HTTPS requests require libcurl";
  return false;
#else
  auto toWide = [](const std::string& s) -> std::wstring {
    if (s.empty())
      return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring w(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &w[0], n);
    return w;
  };

  std::wstring wUrl = toWide(url);
  URL_COMPONENTS uc{};
  uc.dwStructSize = sizeof(uc);
  wchar_t hostBuf[256] = {};
  wchar_t pathBuf[2048] = {};
  uc.lpszHostName = hostBuf;
  uc.dwHostNameLength = 256;
  uc.lpszUrlPath = pathBuf;
  uc.dwUrlPathLength = 2048;

  if (!WinHttpCrackUrl(wUrl.c_str(), static_cast<DWORD>(wUrl.size()), 0, &uc)) {
    outError = "Invalid URL: " + url;
    return false;
  }

  HINTERNET hSession =
      WinHttpOpen(L"LeagueSoccer/0.7.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME,
                  WINHTTP_NO_PROXY_BYPASS, 0);
  if (!hSession) {
    outError = "WinHttpOpen failed";
    return false;
  }

  WinHttpSetTimeouts(hSession, 8000, 8000, 8000, 8000);

#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 0x00000800
#endif
#ifndef WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_1
#define WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_1 0x00000200
#endif
  DWORD secProtocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_1 |
                       WINHTTP_FLAG_SECURE_PROTOCOL_TLS1;
  WinHttpSetOption(hSession, WINHTTP_OPTION_SECURE_PROTOCOLS, &secProtocols, sizeof(secProtocols));

  HINTERNET hConnect = WinHttpConnect(hSession, hostBuf, uc.nPort, 0);
  if (!hConnect) {
    outError = "WinHttpConnect failed";
    WinHttpCloseHandle(hSession);
    return false;
  }

  const DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
  std::wstring wMethod = toWide(method);
  HINTERNET hRequest = WinHttpOpenRequest(hConnect, wMethod.c_str(), pathBuf, nullptr,
                                          WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
  if (!hRequest) {
    outError = "WinHttpOpenRequest failed";
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return false;
  }

  std::wstring headers = L"Content-Type: application/json\r\nAccept: application/json\r\n";
  if (!bearerToken.empty()) {
    headers += L"Authorization: Bearer " + toWide(bearerToken) + L"\r\n";
  }

  const void* bodyPtr = body.empty() ? WINHTTP_NO_REQUEST_DATA : body.data();
  const DWORD bodyLen = static_cast<DWORD>(body.size());

  BOOL sent = WinHttpSendRequest(hRequest, headers.c_str(), static_cast<DWORD>(headers.size()),
                                 const_cast<void*>(bodyPtr), bodyLen, bodyLen, 0);
  if (!sent || !WinHttpReceiveResponse(hRequest, nullptr)) {
    outError = "WinHttpSendRequest/ReceiveResponse failed (err=" +
               std::to_string(GetLastError()) + ")";
    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return false;
  }

  DWORD statusCode = 0;
  DWORD statusSize = sizeof(statusCode);
  WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                      nullptr, &statusCode, &statusSize,
                      WINHTTP_NO_HEADER_INDEX);
  outStatusCode = static_cast<int>(statusCode);

  DWORD avail = 0;
  while (WinHttpQueryDataAvailable(hRequest, &avail) && avail > 0) {
    std::vector<char> buf(avail);
    DWORD downloaded = 0;
    if (WinHttpReadData(hRequest, buf.data(), avail, &downloaded) && downloaded > 0) {
      outResponse.append(buf.data(), downloaded);
    }
    avail = 0;
  }

  WinHttpCloseHandle(hRequest);
  WinHttpCloseHandle(hConnect);
  WinHttpCloseHandle(hSession);
  return true;
#endif
}

}  // namespace online
