// SPDX-License-Identifier: GPL-3.0-or-later
#include "ctr_gles_first_draw.h"
#include "pica_gles_target_seed.h"
#include "oot3d_native_pica_draw_state.h"
#include <fstream>
#include <stdexcept>

namespace Mm3dAndroid {
namespace {
constexpr uint64_t kNamespace=1;
void Require(bool ok,const std::string& message) { if (!ok) throw std::runtime_error(message); }
}
FirstDrawSession::FirstDrawSession(const Oot3dNativeGame::Oot3dPicaPhysicalMemoryView& memory,
        CtrPicaRegisterBridge& bridge) : bridge_(bridge), memory_(memory) {
    std::string error;
    Require(context_.Initialize(&error),error);
    backend_.SetTargetSeedReader([this](const auto& draw,auto& seed,std::string* detail) {
        if (!Mm3d::Android::ReadUniformPicaTargetSeed(draw,memory_,seed,detail)) return false;
        ++seededTargets_;
        return true;
    });
    consumer_=std::make_unique<Mm3d::Android::PicaGlesPacketConsumer>(memory_,backend_,kNamespace);
    bridge_.SetFirstDrawHandler([this](const auto& packet,std::string* detail) { return Submit(packet,detail); });
}
FirstDrawSession::~FirstDrawSession() { bridge_.SetFirstDrawHandler({}); }
bool FirstDrawSession::Submit(const Oot3dNativeGame::Oot3dPicaDrawPacket& packet,std::string* error) {
    if (DrawCount()!=0) {
        if (error) *error="First-draw session already captured a draw";
        return false;
    }
    if (!consumer_->SubmitDrawPacket(packet,error)) return false;
    try {
        Oot3dNativeGame::Oot3dPicaDecodedDrawState state;
        std::string detail;
        Require(Oot3dNativeGame::DecodeOot3dPicaDrawState(packet,state,&detail),detail);
        const auto& fb=state.Framebuffer;
        const auto* target=backend_.FindTarget(kNamespace,fb.ColorPhysicalAddress);
        Require(target!=nullptr,"Accepted first draw has no readable color target");
        const size_t pixels=size_t(target->Width())*target->Height();
        Require(pixels>0 && pixels<=16*1024*1024,"First-draw readback extent exceeds its limit");
        std::vector<uint8_t> rgba(pixels*4);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,target->Framebuffer()); glReadBuffer(GL_COLOR_ATTACHMENT0);
        glBindBuffer(GL_PIXEL_PACK_BUFFER,0);
        glPixelStorei(GL_PACK_ALIGNMENT,1); glPixelStorei(GL_PACK_ROW_LENGTH,0);
        glPixelStorei(GL_PACK_SKIP_ROWS,0); glPixelStorei(GL_PACK_SKIP_PIXELS,0);
        glReadPixels(0,0,target->Width(),target->Height(),GL_RGBA,GL_UNSIGNED_BYTE,rgba.data());
        Require(glGetError()==GL_NO_ERROR,"First-draw GLES pixel readback failed");
        std::ofstream output("first-draw.ppm",std::ios::binary);
        Require(bool(output),"Cannot create private first-draw image");
        output<<"P6\n"<<target->Width()<<' '<<target->Height()<<"\n255\n";
        uint64_t hash=1469598103934665603ULL,nonblack=0;
        for (uint8_t value : rgba) hash=(hash^value)*1099511628211ULL;
        for (size_t i=0;i<pixels;++i) if (rgba[i*4] || rgba[i*4+1] || rgba[i*4+2]) ++nonblack;
        // PPM rows are top-to-bottom; this is the native portrait target, not scanout.
        for (int y=target->Height()-1;y>=0;--y) for (int x=0;x<target->Width();++x)
            output.write(reinterpret_cast<const char*>(rgba.data()+(size_t(y)*target->Width()+x)*4),3);
        output.close();
        Require(bool(output),"Private first-draw image write was incomplete");
        image_={{"file","first-draw.ppm"},{"width",target->Width()},{"height",target->Height()},
            {"color_format",fb.ColorFormat},{"depth_format",fb.DepthFormat},
            {"color_physical_address",fb.ColorPhysicalAddress},{"nonblack_pixels",nonblack},
            {"rgba_fnv1a64",hash},{"native_portrait_target",true},{"presented_in_window",false}};
        return true;
    } catch (const std::exception& failure) {
        if (error) *error=failure.what();
        return false;
    }
}
nlohmann::json FirstDrawSession::Report() const {
    return {{"draws",DrawCount()},{"uniform_guest_targets_seeded",seededTargets_},
        {"initial_attachment_source","verified_uniform_guest_memory"},
        {"captured_vertex_bytes",consumer_->CapturedVertexBytes()},
        {"captured_texture_bytes",consumer_->CapturedTextureBytes()},
        {"image_written",!image_.is_null()},{"image",image_},
        {"renderer",reinterpret_cast<const char*>(glGetString(GL_RENDERER))},
        {"gles",reinterpret_cast<const char*>(glGetString(GL_VERSION))},
        {"presented_in_window",false},{"scope","first_draw_only_no_guest_gpu_coherence"}};
}
}
