// ProgramStore in memory, for host tests.
#pragma once

#include <cstdio>
#include <cstring>
#include <map>
#include <string>

#include "storage/program_store.h"

namespace lpu {

class MemoryPrograms : public ProgramStore {
 public:
  size_t list(ProgramId* out, size_t max) override {
    size_t count = 0;
    for (const auto& program : programs) {
      if (count < max) snprintf(out[count++].text, ProgramId::kSize, "%s", program.first.c_str());
    }
    return count;
  }
  size_t read(const char* id, char* out, size_t size) override {
    const auto found = programs.find(id);
    if (found == programs.end() || found->second.size() > size) return 0;
    memcpy(out, found->second.data(), found->second.size());
    return found->second.size();
  }
  bool write(const char* id, const char* text, size_t length) override {
    if (works) programs[id] = std::string(text, length);
    return works;
  }
  bool remove(const char* id) override { return programs.erase(id) > 0; }

  std::map<std::string, std::string> programs;
  bool works = true;
};

}  // namespace lpu
