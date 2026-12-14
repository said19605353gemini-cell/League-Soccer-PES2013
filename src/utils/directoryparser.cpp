#include "directoryparser.hpp"

#include <algorithm>

#include "base/log.hpp"

namespace fs = std::filesystem;

namespace blunted {

DirectoryParser::DirectoryParser() {}

DirectoryParser::~DirectoryParser() {}

void DirectoryParser::Parse(std::filesystem::path path, const std::string& extension,
                            std::vector<std::string>& files, bool recurse) {
  if (!fs::exists(path) || !fs::is_directory(path)) {
    Log(e_Error, "DirectoryParser", "Parse",
        "Could not open directory " + path.string() + " for reading");
    return;
  }

  std::error_code ec;
  fs::directory_iterator dirIter(path, ec);
  if (ec) {
    Log(e_Error, "DirectoryParser", "Parse",
        "Could not iterate directory " + path.string() + ": " + ec.message());
    return;
  }
  fs::directory_iterator endIter;
  std::vector<fs::path> subdirs;
  std::vector<std::string> localFiles;
  while (dirIter != endIter) {
    if (is_directory(dirIter->status())) {
      if (recurse) {
        subdirs.push_back(path / dirIter->path().filename());
      }
    } else {
      const fs::path filename = dirIter->path().filename();
      if (filename.extension() == "." + extension) {
        localFiles.push_back(path.generic_string() + "/" + filename.generic_string());
      }
    }

    dirIter.increment(ec);
    if (ec) {
      Log(e_Error, "DirectoryParser", "Parse",
          "Could not continue iterating directory " + path.string() + ": " + ec.message());
      return;
    }
  }

  std::sort(subdirs.begin(), subdirs.end(), [](const fs::path& a, const fs::path& b) {
    return a.filename().generic_string() < b.filename().generic_string();
  });
  std::sort(localFiles.begin(), localFiles.end());

  for (const auto& subdir : subdirs) {
    Parse(subdir, extension, files, recurse);
  }
  files.insert(files.end(), localFiles.begin(), localFiles.end());
}

}  // namespace blunted
