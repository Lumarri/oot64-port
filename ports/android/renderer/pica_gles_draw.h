// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "gles_render_target.h"
#include "fast/renderer3ds/pica_render_backend.h"
#include <array>
#include <functional>
#include <map>
#include <string>
#include <tuple>

namespace Mm3d::Android {
// Initial consumer of the upstream draw contract. Caller supplies an owned
// target and orders/clears it. Supports streamed vertex/index buffers
// (including per-instance default attributes), UBO bindings 0/4, lighting LUT
// texture at unit 13, raster state, RGBA8 color logic, and ordinary 2D textures
// with mipmaps or captured GPU color targets.
// Shadow producers (FragmentOperationMode != 0) fail closed.
// Owns GL state during Submit; destruction/Release require its context current.
class PicaGlesDraw final {
public:
    using TextureLookup = std::function<GLuint(const Fast::Renderer3ds::PicaTextureView&)>;

    PicaGlesDraw() = default;
    ~PicaGlesDraw() { Release(); }
    PicaGlesDraw(const PicaGlesDraw&) = delete;
    PicaGlesDraw& operator=(const PicaGlesDraw&) = delete;
    bool Submit(const Fast::Renderer3ds::PicaDrawView& draw, GlesRenderTarget& target,
                std::string* error = nullptr, const TextureLookup& gpuTextures = {});
    void Release();
    void AbandonContext(); // Only after context loss; forget handles without GL calls.
    size_t CachedPrograms() const { return programs_.size(); }
private:
    using ProgramKey = std::tuple<std::string,std::string,bool>;
    std::map<ProgramKey,GLuint> programs_;
    GLuint vao_ = 0, indices_ = 0, lightingLutTexture_ = 0;
    uint64_t lightingLutHash_ = 0;
    bool lightingLutValid_ = false;
    std::array<GLuint,16> vertices_{};
    std::array<GLuint,2> uniforms_{};
    std::array<GLuint,3> textures_{};
    std::array<GLuint,3> samplers_{};
};
}
