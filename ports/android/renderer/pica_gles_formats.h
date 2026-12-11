// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <GLES3/gl32.h>
#include <cstdint>
#include <stdexcept>

namespace Mm3d::Android {
// Framebuffer encodings differ from texture encodings: color 2 is RGB565.
inline GLenum PicaColorStorage(uint8_t format) {
    constexpr GLenum formats[]{GL_RGBA8,GL_RGB8,GL_RGB565,GL_RGB5_A1,GL_RGBA4};
    if (format>4) throw std::runtime_error("Unsupported PICA color format");
    return formats[format];
}
inline GLenum PicaDepthStorage(uint8_t format) {
    switch (format) {
    case 0: return GL_DEPTH_COMPONENT16;
    case 2: return GL_DEPTH_COMPONENT24;
    case 3: return GL_DEPTH24_STENCIL8;
    default: throw std::runtime_error("Unsupported PICA depth format");
    }
}
}
