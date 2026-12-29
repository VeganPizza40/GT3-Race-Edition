#include "formats/web_picture.h"

#include <SDL3/SDL.h> // (this copy of stb_image is SDL's own: its types and errors)

#include <climits>
#include <cstdlib>

#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#endif
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_JPEG
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_MAX_DIMENSIONS 4096
#include "../../third_party/stb/stb_image.h"
#if defined(__clang__) || defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

namespace gt3r {

WebPicture decode_web_picture(ByteSpan file) {
    WebPicture p;
    if (file.empty() || file.size() > size_t(INT_MAX)) return p;
    int n = 0;
    stbi_uc* px = stbi_load_from_memory(file.data(), int(file.size()), &p.width, &p.height, &n, 4);
    if (!px) return {};
    p.rgba.assign(px, px + size_t(p.width) * size_t(p.height) * 4);
    stbi_image_free(px);
    return p;
}

} // namespace gt3r
