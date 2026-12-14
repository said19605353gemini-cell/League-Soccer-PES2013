// Copyright 2019 Google LLC & Bastiaan Konings
// Licensed under the Apache License, Version 2.0 (the "License");
// you may not use this file except in compliance with the License.
// You may obtain a copy of the License at
//     http://www.apache.org/licenses/LICENSE-2.0
// Unless required by applicable law or agreed to in writing, software
// distributed under the License is distributed on an "AS IS" BASIS,
// WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
// See the License for the specific language governing permissions and
// limitations under the License.

#include "properties.hpp"

#include <cstdlib>
#include <fstream>
#include <iostream>
#include <sstream>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#include "defines.hpp"
#include "log.hpp"
#include "utils.hpp"

using namespace std;

namespace blunted {

std::string Properties::emptyString = "";

Properties::Properties() {}

Properties::~Properties() {}

bool Properties::Exists(const char* name) const {
  auto iter = properties.find(std::string(name));
  if (iter == properties.end()) {
    return false;
  } else {
    return true;
  }
}

int Properties::EraseWithPrefix(const std::string& prefix) {
  int erased = 0;
  for (auto it = properties.lower_bound(prefix);
       it != properties.end() && it->first.compare(0, prefix.size(), prefix) == 0;) {
    it = properties.erase(it);
    erased++;
  }
  return erased;
}

void Properties::Set(const char* name, const std::string& value) {
  properties[std::string(name)] = value;
}

void Properties::SetInt(const char* name, int value) {
  std::string value_str = int_to_str(value);
  Set(name, value_str);
}

void Properties::Set(const char* name, real value) {
  std::string value_str = real_to_str(value);
  Set(name, value_str);
}

void Properties::SetBool(const char* name, bool value) {
  std::string value_str = value ? "true" : "false";
  Set(name, value_str);
}

const std::string& Properties::Get(const char* name, const std::string& defaultValue) const {
  auto iter = properties.find(std::string(name));
  if (iter == properties.end()) {
    return defaultValue;
  } else {
    return iter->second;
  }
}

bool Properties::GetBool(const char* name, bool defaultValue) const {
  auto iter = properties.find(std::string(name));
  if (iter == properties.end()) {
    return defaultValue;
  } else {
    if (iter->second == "true")
      return true;
    else
      return false;
  }
}

real Properties::GetReal(const char* name, real defaultValue) const {
  auto iter = properties.find(std::string(name));
  if (iter == properties.end()) {
    return defaultValue;
  } else {
    return static_cast<real>(std::atof(iter->second.c_str()));
  }
}

int Properties::GetInt(const char* name, int defaultValue) const {
  auto iter = properties.find(std::string(name));
  if (iter == properties.end()) {
    return defaultValue;
  } else {
    return int(floor(atof(iter->second.c_str())));
  }
}

Vector3 Properties::GetVector3(const char* name, const Vector3& defaultValue) const {
  if (Exists(name)) {
    const std::string& str = Get(name);
    return GetVectorFromString(str);
  } else {
    return defaultValue;
  }
}

void Properties::AddProperties(const Properties* userprops) {
  if (!userprops)
    return;

  const map_Properties* userpropdata = userprops->GetProperties();
  map_Properties::const_iterator iter = userpropdata->begin();

  while (iter != userpropdata->end()) {
    properties[iter->first] = iter->second;
    iter++;
  }
}

void Properties::AddProperties(const Properties& userprops) {
  const map_Properties* userpropdata = userprops.GetProperties();
  map_Properties::const_iterator iter = userpropdata->begin();

  while (iter != userpropdata->end()) {
    properties[iter->first] = iter->second;
    iter++;
  }
}

const map_Properties* Properties::GetProperties() const {
  return &properties;
}

void Properties::LoadFile(const std::string& filename) {
  auto parseLines = [&](const std::vector<std::string>& lines) {
    for (const std::string& line : lines) {
      int param_start = static_cast<int>(line.find_first_of('"')) + 1;
      int param_end = static_cast<int>(line.find_first_of('"', param_start));
      int value_start = static_cast<int>(line.find_first_of('"', param_end + 1)) + 1;
      int value_end = static_cast<int>(line.find_first_of('"', value_start));

      if (param_start > 0 && param_end > param_start && value_start > param_end &&
          value_end >= value_start) {
        std::string param = line.substr(param_start, param_end - param_start);
        std::string value = line.substr(value_start, value_end - value_start);
        this->Set(param.c_str(), value);
      }
    }
  };

  std::vector<std::string> content;
  file_to_vector(filename, content);
  parseLines(content);

#ifdef __EMSCRIPTEN__
  if (filename.find("football.config") != std::string::npos) {
    char* persisted = reinterpret_cast<char*>(MAIN_THREAD_EM_ASM_PTR({
      try {
        const saved = window.localStorage && window.localStorage.getItem("gf_football_config_v1");
        if (!saved) return 0;
        const len = lengthBytesUTF8(saved) + 1;
        const ptr = _malloc(len);
        stringToUTF8(saved, ptr, len);
        return ptr;
      } catch (_) {
        return 0;
      }
    }));
    if (persisted) {
      std::vector<std::string> savedLines;
      std::istringstream iss(persisted);
      std::string line;
      while (std::getline(iss, line)) {
        savedLines.push_back(line);
      }
      std::free(persisted);
      parseLines(savedLines);
    }
  }
#endif
}

void Properties::SaveFile(const std::string& filename) const {
  std::string serialized;
  map_Properties::const_iterator iter = properties.begin();
  while (iter != properties.end()) {
    serialized += "\"" + iter->first + "\" \"" + iter->second + "\"\n";
    iter++;
  }

  ofstream cfile;
  cfile.open(filename.c_str(), ios::out);
  cfile << serialized;
  cfile.close();

#ifdef __EMSCRIPTEN__
  if (filename.find("football.config") != std::string::npos) {
    MAIN_THREAD_EM_ASM({
      try {
        const text = UTF8ToString($0);
        if (window.localStorage) {
          window.localStorage.setItem("gf_football_config_v1", text);
        }
        if (typeof FS !== "undefined" && FS.analyzePath && FS.analyzePath("/persist").exists) {
          FS.writeFile("/persist/football.config", text);
          FS.syncfs(false, () => {});
        }
      } catch (_) {}
    }, serialized.c_str());
  }
#endif
}

void Properties::Print() const {
  map_Properties::const_iterator iter = properties.begin();
  while (iter != properties.end()) {
    std::string bla = "\"" + iter->first + "\" \"" + iter->second + "\"\n";
    cout << bla.c_str();

    iter++;
  }
}

}  // namespace blunted
