// SPDX-License-Identifier: GPL-3.0-or-later
#include "pica_gles_target_seed.h"
#include "pica_gles_formats.h"

namespace Mm3d::Android {
bool ReadUniformPicaTargetSeed(const Fast::Renderer3ds::PicaDrawView& draw,
        const Oot3dNativeGame::Oot3dPicaPhysicalMemoryView& memory,
        PicaGlesBackend::UniformTargetSeed& seed, std::string* error) {
    if (error) error->clear();
    try {
        PicaColorStorage(draw.FramebufferColorFormat); PicaDepthStorage(draw.FramebufferDepthFormat);
        const auto read=[&](uint32_t address,uint32_t bpp)->uint32_t {
            const uint64_t bytes=uint64_t(draw.FramebufferWidth)*draw.FramebufferHeight*bpp;
            if (bytes==0 || bytes>64*1024*1024) throw std::runtime_error("Invalid initial PICA attachment extent");
            const auto view=memory.View(address,static_cast<size_t>(bytes));
            if (!view) throw std::runtime_error("Initial PICA attachment is not mapped in guest memory");
            for (size_t i=bpp;i<view->size();++i)
                if ((*view)[i]!=(*view)[i%bpp])
                    throw std::runtime_error("Nonuniform initial PICA attachment requires full CPU/GPU import");
            uint32_t value=0;
            for (uint32_t i=0;i<bpp;++i) value|=uint32_t((*view)[i])<<(8*i);
            return value;
        };
        PicaGlesBackend::UniformTargetSeed next;
        next.Color=read(draw.FramebufferColorPhysicalAddress,draw.FramebufferColorFormat==0?4:
                        (draw.FramebufferColorFormat==1?3:2));
        next.DepthStencil=read(draw.FramebufferDepthPhysicalAddress,draw.FramebufferDepthFormat==0?2:
                               (draw.FramebufferDepthFormat==2?3:4));
        seed=next;
        return true;
    } catch (const std::exception& failure) {
        if (error) *error=failure.what();
        return false;
    }
}
}
