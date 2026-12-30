// What kind of engine a train sounds like. Parents choose it for every train; whoever remembers
// the trains tells it to whoever makes the sounds. App loop only.
#pragma once

#include <cstdint>

namespace lpu {

// The numbers are stored: add new ones at the end.
enum class Locomotive : uint8_t { Diesel, Steam };
constexpr int kLocomotiveCount = 2;

class LocomotiveChoice {
 public:
  virtual ~LocomotiveChoice() = default;
  // Of the train with this ID, or that this motor belongs to.
  virtual Locomotive locomotiveOf(const char* device) const = 0;
};

}  // namespace lpu
