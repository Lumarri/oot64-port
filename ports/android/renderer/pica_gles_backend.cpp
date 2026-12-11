// SPDX-License-Identifier: GPL-3.0-or-later
#include "pica_gles_backend.h"
#include "pica_gles_formats.h"
#include <algorithm>
#include <stdexcept>

namespace Mm3d::Android {
namespace {
using namespace Fast::Renderer3ds;
void Check(bool value, const char* error) { if (!value) throw std::runtime_error(error); }
template<class F> bool Attempt(std::string* error, F&& action) {
    if (error) error->clear();
    try { action(); return true; }
    catch (const std::exception& failure) { if (error) *error=failure.what(); return false; }
}
struct Range { uint64_t Start, End; };
Range MemoryRange(uint32_t address, uint64_t size) {
    Check(address && size && uint64_t(address)+size<=0x100000000ULL,"Invalid PICA physical range");
    return {address,uint64_t(address)+size};
}
bool Overlap(Range a, Range b) { return a.Start<b.End && b.Start<a.End; }
bool Covers(Range a, Range b) { return a.Start<=b.Start && a.End>=b.End; }
Range ImageRange(uint32_t address, const GlesRenderTarget& image, uint32_t bytesPerPixel = 4) {
    return MemoryRange(address,uint64_t(image.Width())*image.Height()*bytesPerPixel);
}
uint32_t ColorBytesPerPixel(uint8_t format) {
    Check(format<=4,"Unsupported PICA color format");
    return format==0?4U:(format==1?3U:2U);
}
uint32_t DepthBytesPerPixel(uint8_t format) {
    Check(format==0 || format==2 || format==3,"Unsupported PICA depth format");
    return format==3?4U:(format==2?3U:2U);
}
uint8_t TextureFormat(uint8_t colorFormat) {
    return colorFormat==2?3:(colorFormat==3?2:colorFormat);
}
void Clear(const GlesRenderTarget& image, bool color, bool depth, uint32_t value=0) {
    glBindFramebuffer(GL_FRAMEBUFFER,image.Framebuffer());
    glDisable(GL_SCISSOR_TEST);
    GLbitfield mask=0;
    if (color) {
        glColorMask(GL_TRUE,GL_TRUE,GL_TRUE,GL_TRUE);
        const auto unorm=[](uint32_t v,uint32_t max) { return float(v)/float(max); };
        const uint32_t packed=value&0xFFFF;
        switch (image.ColorFormat()) {
        case GL_RGB8: glClearColor(unorm((value>>16)&255,255),unorm((value>>8)&255,255),unorm(value&255,255),1); break;
        case GL_RGB565: glClearColor(unorm(packed>>11,31),unorm((packed>>5)&63,63),unorm(packed&31,31),1); break;
        case GL_RGB5_A1: glClearColor(unorm(packed>>11,31),unorm((packed>>6)&31,31),unorm((packed>>1)&31,31),packed&1); break;
        case GL_RGBA4: glClearColor(unorm(packed>>12,15),unorm((packed>>8)&15,15),unorm((packed>>4)&15,15),unorm(packed&15,15)); break;
        default: // Guest RGBA8 is stored as bytes A,B,G,R.
            glClearColor(unorm((value>>24)&255,255),unorm((value>>16)&255,255),
                         unorm((value>>8)&255,255),unorm(value&255,255)); break;
        }
        mask|=GL_COLOR_BUFFER_BIT;
    }
    if (depth) {
        glDepthMask(GL_TRUE); glStencilMask(255);
        glClearDepthf(image.DepthFormat()==GL_DEPTH_COMPONENT16?
                      float(value&0xFFFF)/65535.f:float(value&0xFFFFFF)/16777215.f);
        mask|=GL_DEPTH_BUFFER_BIT;
        if (image.DepthFormat()==GL_DEPTH24_STENCIL8) {
            glClearStencil(value>>24); mask|=GL_STENCIL_BUFFER_BIT;
        }
    }
    glClear(mask);
    Check(glGetError()==GL_NO_ERROR,"GLES error clearing PICA target");
}
void ValidateFillPattern(uint32_t value, uint32_t bytesPerPixel) {
    // A repeated 32-bit GX pattern must describe one constant attachment value
    // before it can be represented by glClear (e.g. 24-bit pixels rotate bytes).
    if (bytesPerPixel==2) Check((value&0xFFFF)==(value>>16),"Nonuniform packed PICA fill requires byte materialization");
    if (bytesPerPixel==3) Check(value==((value&255)*0x01010101U),"Nonuniform 24-bit PICA fill requires byte materialization");
}
// Refuse partial writes rather than silently preserving stale GPU contents.
void ValidateFill(Range fill, Range color, Range depth) {
    Check((!Overlap(fill,color)||Covers(fill,color)) && (!Overlap(fill,depth)||Covers(fill,depth)),
          "Partial PICA target fills require guest/GPU coherence support");
    if (Overlap(fill,color)||Overlap(fill,depth))
        Check((fill.Start==color.Start && fill.End==color.End) ||
              (fill.Start==depth.Start && fill.End==depth.End),
              "Initial PICA fills must exactly match one target attachment");
}
}

const GlesRenderTarget* PicaGlesBackend::FindTarget(uint64_t ns, uint32_t address) const {
    for (const auto& target : targets_)
        if (target.Namespace==ns && target.ColorAddress==address) return target.Image.get();
    return nullptr;
}

const GlesRenderTarget* PicaGlesBackend::FindDisplay(uint64_t ns,uint32_t address) const {
    for (const auto& display : displays_)
        if (display.Namespace==ns && display.Address==address) return display.Image.get();
    return nullptr;
}

bool PicaGlesBackend::ConfigurePresentation(GLuint framebuffer,GLsizei width,GLsizei height,std::string* error) {
    return Attempt(error,[&] {
        GLint limits[2]{}; glGetIntegerv(GL_MAX_VIEWPORT_DIMS,limits);
        Check(width>0 && height>0 && width<=limits[0] && height<=limits[1],"Invalid presentation extent");
        Check(glGetError()==GL_NO_ERROR,"Pre-existing GLES error before presentation configuration");
        Check(framebuffer==0 || glIsFramebuffer(framebuffer),"Invalid presentation framebuffer");
        for (const auto& target : targets_) Check(framebuffer!=target.Image->Framebuffer(),"Presentation cannot overwrite a PICA target");
        for (const auto& display : displays_) Check(framebuffer!=display.Image->Framebuffer(),"Presentation cannot overwrite a transfer image");
        for (const auto& capture : capturedTargets_) Check(framebuffer!=capture.Image->Framebuffer(),"Presentation cannot overwrite a GPU snapshot");
        GLint previous=0; glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING,&previous);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,framebuffer);
        const auto status=glCheckFramebufferStatus(GL_DRAW_FRAMEBUFFER);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,previous);
        Check(status==GL_FRAMEBUFFER_COMPLETE && glGetError()==GL_NO_ERROR,"Incomplete presentation framebuffer");
        presentation_=Presentation{framebuffer,width,height};
    });
}

bool PicaGlesBackend::SubmitPicaDraw(const PicaDrawView& draw, std::string* error) {
    return Attempt(error,[&] {
        const uint32_t colorBpp=ColorBytesPerPixel(draw.FramebufferColorFormat);
        const uint32_t depthBpp=DepthBytesPerPixel(draw.FramebufferDepthFormat);
        Check(draw.FramebufferColorPhysicalAddress%4==0 && draw.FramebufferDepthPhysicalAddress%4==0,
              "Unaligned PICA target physical address");
        const auto color=MemoryRange(draw.FramebufferColorPhysicalAddress,
                                     uint64_t(draw.FramebufferWidth)*draw.FramebufferHeight*colorBpp);
        const auto depth=MemoryRange(draw.FramebufferDepthPhysicalAddress,
                                     uint64_t(draw.FramebufferWidth)*draw.FramebufferHeight*depthBpp);
        Check(!Overlap(color,depth),"PICA color and depth ranges overlap");
        Target* selected=nullptr;
        for (auto& target : targets_) {
            if (target.Namespace!=draw.RenderTargetNamespace) continue;
            const auto oldColor=ImageRange(target.ColorAddress,*target.Image,ColorBytesPerPixel(target.ColorFormat));
            const auto oldDepth=ImageRange(target.DepthAddress,*target.Image,DepthBytesPerPixel(target.DepthFormat));
            if (target.ColorAddress==draw.FramebufferColorPhysicalAddress &&
                target.DepthAddress==draw.FramebufferDepthPhysicalAddress &&
                target.ColorFormat==draw.FramebufferColorFormat &&
                target.DepthFormat==draw.FramebufferDepthFormat &&
                target.Image->Width()==draw.FramebufferWidth && target.Image->Height()==draw.FramebufferHeight)
                selected=&target;
            else Check(!Overlap(color,oldColor)&&!Overlap(color,oldDepth)&&
                       !Overlap(depth,oldColor)&&!Overlap(depth,oldDepth),
                       "Aliased PICA targets require guest/GPU coherence support");
        }
        for (const auto& display : displays_) if (display.Namespace==draw.RenderTargetNamespace) {
            const auto range=ImageRange(display.Address,*display.Image,ColorBytesPerPixel(display.OutputFormat));
            Check(!Overlap(color,range)&&!Overlap(depth,range),"PICA target aliases a display image");
        }
        const auto findGpuTexture=[&](const PicaTextureView& texture) -> GLuint {
            if (texture.CopyReferences.size()!=1U) return 0;
            const auto& ref=texture.CopyReferences.front();
            if (ref.PhysicalAddress!=texture.PhysicalAddress || ref.CompletionId==0U ||
                texture.NativeType!=0 || texture.MinMipLevel!=0 || texture.MaxMipLevel!=0) return 0;
            for (const auto& captured : capturedTargets_) {
                if (captured.Namespace==draw.RenderTargetNamespace &&
                    captured.CompletionId==ref.CompletionId &&
                    captured.AfterDrawSubmissionId==ref.AfterDrawSubmissionId &&
                    captured.Address==ref.PhysicalAddress && captured.NativeFormat==texture.NativeFormat &&
                    captured.Image->Width()==texture.Width && captured.Image->Height()==texture.Height &&
                    ref.ByteCount==uint64_t(texture.Width)*texture.Height*ColorBytesPerPixel(captured.ColorFormat))
                    return captured.Image->Color();
            }
            return 0;
        };
        for (const auto& texture : draw.Textures) {
            if (!texture.CopyReferences.empty()) {
                Check(findGpuTexture(texture)!=0,"GPU copy texture reference is missing or unsupported");
                continue;
            }
            if (texture.NativeBytes.empty()) continue; // The draw validator reports missing bytes.
            const auto sampled=MemoryRange(texture.PhysicalAddress,texture.NativeBytes.size());
            Check(!Overlap(sampled,color)&&!Overlap(sampled,depth),"PICA feedback textures are not yet supported");
            for (const auto& target : targets_) if (target.Namespace==draw.RenderTargetNamespace)
                Check(!Overlap(sampled,ImageRange(target.ColorAddress,*target.Image,ColorBytesPerPixel(target.ColorFormat))) &&
                      !Overlap(sampled,ImageRange(target.DepthAddress,*target.Image,DepthBytesPerPixel(target.DepthFormat))),
                      "PICA target textures require guest/GPU coherence support");
            for (const auto& display : displays_) if (display.Namespace==draw.RenderTargetNamespace)
                Check(!Overlap(sampled,ImageRange(display.Address,*display.Image,ColorBytesPerPixel(display.OutputFormat))),
                      "Display textures require guest/GPU coherence support");
        }
        for (const auto& fill : pendingFills_) if (fill.RenderTargetNamespace==draw.RenderTargetNamespace)
        {
            const Range range{fill.StartPhysicalAddress,fill.EndPhysicalAddress};
            ValidateFill(range,color,depth);
            if (Overlap(range,color)) ValidateFillPattern(fill.Value,colorBpp);
            if (Overlap(range,depth)) ValidateFillPattern(fill.Value,depthBpp);
        }
        Check(glGetError()==GL_NO_ERROR,"Pre-existing GLES error before backend draw");
        bool created=false;
        if (!selected) {
            Check(targets_.size()<256,"GLES PICA target limit reached");
            UniformTargetSeed seed;
            std::string detail;
            if (seedReader_ && !seedReader_(draw,seed,&detail)) throw std::runtime_error(detail);
            auto image=std::make_unique<GlesRenderTarget>();
            if (!image->Resize(draw.FramebufferWidth,draw.FramebufferHeight,&detail,
                               PicaColorStorage(draw.FramebufferColorFormat),PicaDepthStorage(draw.FramebufferDepthFormat)))
                throw std::runtime_error(detail);
            Clear(*image,true,false,seed.Color); Clear(*image,false,true,seed.DepthStencil);
            targets_.push_back({draw.RenderTargetNamespace,draw.FramebufferColorPhysicalAddress,
                                draw.FramebufferDepthPhysicalAddress,draw.FramebufferColorFormat,
                                draw.FramebufferDepthFormat,std::move(image)});
            selected=&targets_.back(); created=true;
        }
        try {
            // A pending fill belongs to the first later target that consumes it.
            // Preserve it across a rejected draw so retrying observes the same state.
            for (const auto& fill : pendingFills_) if (fill.RenderTargetNamespace==selected->Namespace) {
                const Range range{fill.StartPhysicalAddress,fill.EndPhysicalAddress};
                if (Overlap(range,color)||Overlap(range,depth))
                    Clear(*selected->Image,Covers(range,color),Covers(range,depth),fill.Value);
            }
            std::string detail;
            if (!draws_.Submit(draw,*selected->Image,&detail,findGpuTexture)) throw std::runtime_error(detail);
        } catch (...) {
            if (created) targets_.pop_back();
            throw;
        }
        std::erase_if(pendingFills_,[&](const auto& fill) {
            const Range range{fill.StartPhysicalAddress,fill.EndPhysicalAddress};
            return fill.RenderTargetNamespace==draw.RenderTargetNamespace && (Overlap(range,color)||Overlap(range,depth));
        });
    });
}

bool PicaGlesBackend::ClearPicaRenderTarget(uint64_t ns,uint32_t address,std::string* error) {
    return Attempt(error,[&] {
        Check(address!=0,"Invalid PICA target clear address");
        Check(glGetError()==GL_NO_ERROR,"Pre-existing GLES error before target clear");
        if (const auto* image=FindTarget(ns,address)) {
            Clear(*image,true,false); Clear(*image,false,true,0xFFFFFF);
        }
    });
}

bool PicaGlesBackend::SubmitPicaMemoryFill(const PicaMemoryFillView& fill,std::string* error) {
    return Attempt(error,[&] {
        Check(fill.StartPhysicalAddress && fill.EndPhysicalAddress>fill.StartPhysicalAddress &&
              fill.StartPhysicalAddress%4==0 && fill.EndPhysicalAddress%4==0 &&
              (fill.Control&0x201)==0x201 && (fill.Control&~0x203)==0,
              "Initial GLES fills require enabled, aligned 32-bit writes");
        const Range range{fill.StartPhysicalAddress,fill.EndPhysicalAddress};
        for (const auto& display : displays_) if (display.Namespace==fill.RenderTargetNamespace)
            Check(!Overlap(range,ImageRange(display.Address,*display.Image,ColorBytesPerPixel(display.OutputFormat))),
                  "PICA fill aliases a display image");
        bool matched=false;
        for (const auto& target : targets_) if (target.Namespace==fill.RenderTargetNamespace) {
            const auto color=ImageRange(target.ColorAddress,*target.Image,ColorBytesPerPixel(target.ColorFormat));
            const auto depth=ImageRange(target.DepthAddress,*target.Image,DepthBytesPerPixel(target.DepthFormat));
            ValidateFill(range,color,depth); matched|=Overlap(range,color)||Overlap(range,depth);
            if (Overlap(range,color)) ValidateFillPattern(fill.Value,ColorBytesPerPixel(target.ColorFormat));
            if (Overlap(range,depth)) ValidateFillPattern(fill.Value,DepthBytesPerPixel(target.DepthFormat));
        }
        // Ordered overlapping pending fills need byte-range splitting. Refuse them
        // until that exists; exact range replacement is safe and keeps the latest.
        auto previous=pendingFills_.end();
        for (auto it=pendingFills_.begin();it!=pendingFills_.end();++it) {
            if (it->RenderTargetNamespace!=fill.RenderTargetNamespace) continue;
            const Range old{it->StartPhysicalAddress,it->EndPhysicalAddress};
            if (old.Start==range.Start && old.End==range.End) previous=it;
            else Check(!Overlap(range,old),"Overlapping pending PICA fills are not yet supported");
        }
        if (!matched && previous==pendingFills_.end()) Check(pendingFills_.size()<512,"Pending PICA fill limit reached");
        Check(glGetError()==GL_NO_ERROR,"Pre-existing GLES error before PICA fill");
        for (const auto& target : targets_) if (target.Namespace==fill.RenderTargetNamespace) {
            const auto color=ImageRange(target.ColorAddress,*target.Image,ColorBytesPerPixel(target.ColorFormat));
            const auto depth=ImageRange(target.DepthAddress,*target.Image,DepthBytesPerPixel(target.DepthFormat));
            if (Overlap(range,color)||Overlap(range,depth)) Clear(*target.Image,Covers(range,color),Covers(range,depth),fill.Value);
        }
        if (matched) { if (previous!=pendingFills_.end()) pendingFills_.erase(previous); }
        else if (previous!=pendingFills_.end()) *previous=fill;
        else pendingFills_.push_back(fill);
    });
}

bool PicaGlesBackend::SubmitPicaDisplayTransfer(const PicaDisplayTransferView& transfer,std::string* error) {
    return Attempt(error,[&] {
        Check(!transfer.MaterializeGuest && transfer.TextureCopyBytes==0,
              "Guest materialization and raw texture copies are not yet supported");
        if (transfer.RenderTargetCapture) {
            Check(!transfer.Present && transfer.CompletionId!=0 &&
                  transfer.InputWidth>0 && transfer.InputHeight>0 &&
                  transfer.InputPhysicalAddress!=0 && transfer.Flags==0 &&
                  transfer.OutputPhysicalAddress==transfer.InputPhysicalAddress &&
                  transfer.OutputWidth==transfer.InputWidth && transfer.OutputHeight==transfer.InputHeight,
                  "Invalid PICA render target capture");
            for (const auto& existing : capturedTargets_) {
                if (existing.Namespace==transfer.RenderTargetNamespace &&
                    existing.CompletionId==transfer.CompletionId &&
                    existing.AfterDrawSubmissionId==transfer.AfterDrawSubmissionId) {
                    Check(existing.Address==transfer.InputPhysicalAddress &&
                          existing.Image->Width()==transfer.InputWidth && existing.Image->Height()==transfer.InputHeight,
                          "GPU capture identity was reused for a different surface");
                    return;
                }
            }
            const GlesRenderTarget* source=nullptr;
            uint8_t sourceFormat=0;
            for (const auto& target : targets_) {
                if (target.Namespace==transfer.RenderTargetNamespace &&
                    target.ColorAddress==transfer.InputPhysicalAddress &&
                    target.Image->Width()==transfer.InputWidth &&
                    target.Image->Height()==transfer.InputHeight) {
                    source=target.Image.get();
                    sourceFormat=target.ColorFormat;
                    break;
                }
            }
            Check(source!=nullptr,"PICA render target capture source is missing");
            ReserveCapture();
            Check(glGetError()==GL_NO_ERROR,"Pre-existing GLES error before target capture");
            auto capture=std::make_unique<GlesRenderTarget>();
            std::string detail;
            if (!capture->Resize(transfer.InputWidth,transfer.InputHeight,&detail)) throw std::runtime_error(detail);
            glBindFramebuffer(GL_READ_FRAMEBUFFER,source->Framebuffer());
            glReadBuffer(GL_COLOR_ATTACHMENT0);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER,capture->Framebuffer());
            glDisable(GL_SCISSOR_TEST);
            glBlitFramebuffer(0,0,transfer.InputWidth,transfer.InputHeight,
                              0,0,transfer.InputWidth,transfer.InputHeight,GL_COLOR_BUFFER_BIT,GL_NEAREST);
            Check(glGetError()==GL_NO_ERROR,"GLES error capturing render target");
            capturedTargets_.push_back({transfer.RenderTargetNamespace,transfer.CompletionId,
                                        transfer.AfterDrawSubmissionId,transfer.InputPhysicalAddress,
                                        sourceFormat,TextureFormat(sourceFormat),std::move(capture)});
            return;
        }
        // Color formats 0..4, linear or tiled output, optional flip, 1x/2x/2x2 scaling.
        Check((transfer.Flags&~0x03007723U)==0,"Unsupported PICA display transfer flags or format");
        const unsigned scaling=(transfer.Flags>>24)&3;
        const uint8_t inputFormat=static_cast<uint8_t>((transfer.Flags>>8)&7);
        const uint8_t outputFormat=static_cast<uint8_t>((transfer.Flags>>12)&7);
        Check((transfer.Flags&8U)==0 && (transfer.Flags&0x10000U)==0 && scaling<=2 &&
              inputFormat<=4 && outputFormat<=4,"Unsupported PICA display transfer scaling or format");
        const bool inputLinear=(transfer.Flags&2)!=0, dontSwizzle=(transfer.Flags&32)!=0;
        Check(transfer.PresentationMode==PicaPresentationMode::Replace ||
              transfer.PresentationMode==PicaPresentationMode::AlphaOverlay,"Invalid presentation mode");
        Check(!transfer.Present || presentation_.has_value(),"Host has not configured a presentation surface");
        Check(transfer.InputWidth>0 && transfer.InputHeight>0 &&
              transfer.OutputWidth>0 && transfer.OutputHeight>0,
              "Invalid PICA display transfer dimensions");
        const Target* sourceTarget=nullptr;
        for (const auto& target : targets_) if (target.Namespace==transfer.RenderTargetNamespace &&
                target.ColorAddress==transfer.InputPhysicalAddress) sourceTarget=&target;
        Check(sourceTarget!=nullptr,"PICA display transfer source is missing");
        Check(inputFormat==sourceTarget->ColorFormat,"PICA transfer input format disagrees with its GPU source");
        const auto* source=sourceTarget->Image.get();
        Check(transfer.InputWidth==source->Width() && transfer.InputHeight==source->Height(),
              "Initial display transfer requires the complete source extent");
        const unsigned horizontalSamples=scaling?2:1, verticalSamples=scaling==2?2:1;
        Check(unsigned(transfer.OutputWidth)*horizontalSamples==transfer.InputWidth &&
              unsigned(transfer.OutputHeight)*verticalSamples==transfer.InputHeight,
              "Display transfer dimensions do not match its scaling mode");
        Check(transfer.OutputPhysicalAddress%4==0,"Unaligned display output address");
        const auto output=MemoryRange(transfer.OutputPhysicalAddress,
                                     uint64_t(transfer.OutputWidth)*transfer.OutputHeight*ColorBytesPerPixel(outputFormat));
        for (const auto& target : targets_) if (target.Namespace==transfer.RenderTargetNamespace)
            Check(!Overlap(output,ImageRange(target.ColorAddress,*target.Image,ColorBytesPerPixel(target.ColorFormat))) &&
                  !Overlap(output,ImageRange(target.DepthAddress,*target.Image,DepthBytesPerPixel(target.DepthFormat))),
                  "Display output aliases a PICA target");
        auto previous=displays_.end();
        for (auto it=displays_.begin();it!=displays_.end();++it) if (it->Namespace==transfer.RenderTargetNamespace) {
            const auto range=ImageRange(it->Address,*it->Image,ColorBytesPerPixel(it->OutputFormat));
            if (it->Address==transfer.OutputPhysicalAddress) previous=it;
            else Check(!Overlap(output,range),"Aliased PICA display outputs are not yet supported");
        }
        for (const auto& fill : pendingFills_) if (fill.RenderTargetNamespace==transfer.RenderTargetNamespace)
            Check(!Overlap(output,{fill.StartPhysicalAddress,fill.EndPhysicalAddress}),"Display output overlaps a pending fill");
        Check(previous!=displays_.end() || displays_.size()<256,"GLES display image limit reached");
        const bool captureCopy=transfer.CompletionId!=0 && inputLinear!=dontSwizzle;
        if (captureCopy) {
            Check((transfer.Flags&1)==0,"Flipped GPU texture copies are not yet supported");
            for (const auto& capture : capturedTargets_)
                Check(capture.Namespace!=transfer.RenderTargetNamespace ||
                      capture.CompletionId!=transfer.CompletionId || capture.AfterDrawSubmissionId!=transfer.AfterDrawSubmissionId,
                      "GPU transfer producer identity was reused");
            ReserveCapture();
        }
        Check(glGetError()==GL_NO_ERROR,"Pre-existing GLES error before display transfer");
        auto image=std::make_unique<GlesRenderTarget>();
        std::string detail;
        if (!image->Resize(transfer.OutputWidth,transfer.OutputHeight,&detail,PicaColorStorage(outputFormat)))
            throw std::runtime_error(detail);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,source->Framebuffer());
        glReadBuffer(GL_COLOR_ATTACHMENT0);
        glBindFramebuffer(GL_DRAW_FRAMEBUFFER,image->Framebuffer());
        glDisable(GL_SCISSOR_TEST);
        glBlitFramebuffer(0,0,transfer.InputWidth,transfer.InputHeight,0,0,transfer.OutputWidth,transfer.OutputHeight,
                          GL_COLOR_BUFFER_BIT,scaling?GL_LINEAR:GL_NEAREST);
        Check(glGetError()==GL_NO_ERROR,"GLES error copying display transfer");
        // Tiled transfers that have a completion ID may also be sampled by later draws.
        std::unique_ptr<GlesRenderTarget> copy;
        if (captureCopy) {
            copy=std::make_unique<GlesRenderTarget>();
            if (!copy->Resize(transfer.OutputWidth,transfer.OutputHeight,&detail)) throw std::runtime_error(detail);
            glBindFramebuffer(GL_READ_FRAMEBUFFER,image->Framebuffer());
            glReadBuffer(GL_COLOR_ATTACHMENT0);
            glBindFramebuffer(GL_DRAW_FRAMEBUFFER,copy->Framebuffer());
            glBlitFramebuffer(0,0,transfer.OutputWidth,transfer.OutputHeight,0,0,transfer.OutputWidth,transfer.OutputHeight,
                              GL_COLOR_BUFFER_BIT,GL_NEAREST);
            Check(glGetError()==GL_NO_ERROR,"GLES error snapshotting tiled display transfer");
        }
        if (transfer.Present) {
            const bool flip=((!inputLinear!=(inputLinear!=dontSwizzle))^((transfer.Flags&1)!=0));
            if (!scanout_.Present(*image,presentation_->Framebuffer,presentation_->Width,presentation_->Height,
                                  flip,transfer.PresentationMode==PicaPresentationMode::AlphaOverlay,&detail))
                throw std::runtime_error(detail);
        }
        if (copy) capturedTargets_.push_back({transfer.RenderTargetNamespace,transfer.CompletionId,
            transfer.AfterDrawSubmissionId,transfer.OutputPhysicalAddress,outputFormat,TextureFormat(outputFormat),std::move(copy)});
        // Publish an owned snapshot only after copy/presentation succeeds. Later
        // draws to the source cannot alter a display already transferred.
        if (previous==displays_.end()) displays_.push_back({transfer.RenderTargetNamespace,transfer.OutputPhysicalAddress,outputFormat,std::move(image)});
        else { previous->OutputFormat=outputFormat; previous->Image=std::move(image); }
    });
}
bool PicaGlesBackend::QueuePicaCompletion(uint64_t id,std::string* error) {
    return Attempt(error,[&] {
        Check(id!=0,"Invalid PICA completion identity");
        Check(completions_.size()<1024,"Pending PICA completion limit reached");
        // Like upstream GL, completion acknowledges synchronous copying of guest
        // spans, not a GPU-idle fence. GLES preserves draw order in this context.
        completions_.push_back(id);
    });
}
std::vector<uint64_t> PicaGlesBackend::TakePicaCompletions() {
    auto result=std::move(completions_); completions_.clear(); return result;
}
void PicaGlesBackend::ReserveCapture() {
    if (capturedTargets_.size()<256) return;
    std::erase_if(capturedTargets_,[&](const auto& item) {
        return std::none_of(pinnedCopies_.begin(),pinnedCopies_.end(),[&](const auto& pin) {
            const auto range=ImageRange(item.Address,*item.Image,ColorBytesPerPixel(item.ColorFormat));
            return pin.CompletionId==item.CompletionId && pin.AfterDrawSubmissionId==item.AfterDrawSubmissionId &&
                   Overlap(range,{pin.PhysicalAddress,uint64_t(pin.PhysicalAddress)+pin.ByteCount});
        });
    });
    Check(capturedTargets_.size()<256,"GLES captured target limit reached");
}
bool PicaGlesBackend::SetPinnedPicaTextureCopies(
    std::span<const Fast::Renderer3ds::PicaTextureCopyReference> copies,
    std::string* error) {
    return Attempt(error,[&] {
        for (const auto& pin : copies) {
            Check(pin.CompletionId!=0,"Invalid pinned GPU producer");
            MemoryRange(pin.PhysicalAddress,pin.ByteCount);
        }
        pinnedCopies_.assign(copies.begin(),copies.end());
        std::erase_if(capturedTargets_,[&](const auto& item) {
            return std::none_of(pinnedCopies_.begin(),pinnedCopies_.end(),[&](const auto& pin) {
                const auto range=ImageRange(item.Address,*item.Image,ColorBytesPerPixel(item.ColorFormat));
                return pin.CompletionId==item.CompletionId && pin.AfterDrawSubmissionId==item.AfterDrawSubmissionId &&
                       Overlap(range,{pin.PhysicalAddress,uint64_t(pin.PhysicalAddress)+pin.ByteCount});
            });
        });
    });
}
bool PicaGlesBackend::ResetPicaState(std::string* error) {
    return Attempt(error,[&] {
        Check(glGetError()==GL_NO_ERROR,"Pre-existing GLES error before PICA reset");
        glFinish();
        Check(glGetError()==GL_NO_ERROR,"GLES error waiting for PICA reset");
        targets_.clear(); displays_.clear(); capturedTargets_.clear();
        pinnedCopies_.clear(); pendingFills_.clear(); completions_.clear();
        presentation_.reset(); seedReader_={}; draws_.Release(); scanout_.Release();
    });
}
void PicaGlesBackend::AbandonContext() {
    for (auto& target : targets_) target.Image->AbandonContext();
    for (auto& display : displays_) display.Image->AbandonContext();
    for (auto& captured : capturedTargets_) captured.Image->AbandonContext();
    targets_.clear(); displays_.clear(); capturedTargets_.clear();
    pinnedCopies_.clear(); pendingFills_.clear(); completions_.clear();
    presentation_.reset(); seedReader_={}; draws_.AbandonContext(); scanout_.AbandonContext();
}
}
