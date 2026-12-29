#pragma once

// A picture from the web (the Mod Shop's: JPEG or PNG) as RGBA.

#include "base/bytes.h"

#include <vector>

namespace gt3r {

struct WebPicture {
    int width = 0, height = 0;
    std::vector<u8> rgba;
};
// Empty when it is neither, is damaged, or is larger than 4096 either way.
WebPicture decode_web_picture(ByteSpan file);

} // namespace gt3r
