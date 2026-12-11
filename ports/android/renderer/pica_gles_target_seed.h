// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "pica_gles_backend.h"
#include "oot3d_native_pica_submission.h"

namespace Mm3d::Android {
bool ReadUniformPicaTargetSeed(const Fast::Renderer3ds::PicaDrawView& draw,
    const Oot3dNativeGame::Oot3dPicaPhysicalMemoryView& memory,
    PicaGlesBackend::UniformTargetSeed& seed, std::string* error);
}
