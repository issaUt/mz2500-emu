#pragma once
#include <cstdint>
// Capture and coordinate-route changes invalidate pending host input.
struct MouseInputSession {
 bool initialized=false,captured=false,absolute=false;std::uint32_t epoch=0;
 bool update(std::uint32_t generation,bool capture,bool coordinates){
  const bool changed=!initialized||epoch!=generation||captured!=capture||absolute!=coordinates;
  initialized=true;epoch=generation;captured=capture;absolute=coordinates;return changed;
 }
};
