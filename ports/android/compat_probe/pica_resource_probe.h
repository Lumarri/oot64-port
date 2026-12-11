// SPDX-License-Identifier: GPL-3.0-or-later
#include "pica_gles_backend.h"

static void TestPicaFormats(Fast::Renderer3ds::PicaDrawView draw) {
    using namespace Fast::Renderer3ds;
    Mm3d::Android::PicaGlesBackend backend;
    std::string error;
    draw.FramebufferColorPhysicalAddress=0x100000; draw.FramebufferDepthPhysicalAddress=0x200000;
    draw.FragmentShaderSource=R"glsl(#version 450
layout(location=0) out vec4 pica_color;
void main() { pica_color=vec4(0.25,0.375,0.40625,0.25); }
)glsl";
    const auto submit=[&] {
        if (!backend.SubmitPicaDraw(draw,&error)) throw std::runtime_error("Native format: "+error);
        glBindFramebuffer(GL_READ_FRAMEBUFFER,backend.FindTarget(draw.RenderTargetNamespace,0x100000)->Framebuffer());
    };
    const auto nearPixel=[&](std::array<unsigned char,4> expected) {
        std::array<unsigned char,4> actual{};
        glReadPixels(32,32,1,1,GL_RGBA,GL_UNSIGNED_BYTE,actual.data());
        Require(glGetError()==GL_NO_ERROR,"Native format read failed");
        for (size_t i=0;i<4;++i) if (std::abs(int(actual[i])-int(expected[i]))>2)
            throw std::runtime_error("Native format "+std::to_string(draw.FramebufferColorFormat)+
                " channel "+std::to_string(i)+" actual="+std::to_string(actual[i])+" expected="+std::to_string(expected[i]));
    };
    // Quantization and alpha must follow the native attachment, not RGBA8.
    const std::array<std::array<unsigned char,4>,5> colors{{
        {64,96,104,64},{64,96,104,255},{66,97,107,255},{66,99,107,0},{68,102,102,68}}};
    const std::array<uint32_t,5> fills{0x00FF00FF,0x55555555,0x07E007E0,0x003F003F,0xFF0FFF0F};
    const std::array<std::array<unsigned char,4>,5> fillColors{{
        {0,255,0,255},{85,85,85,255},{0,255,0,255},{0,0,255,255},{255,255,0,255}}};
    for (uint8_t color=0;color<5;++color) for (uint8_t depth : {0,2,3}) {
        draw.RenderTargetNamespace=100+color*4+depth;
        draw.FramebufferColorFormat=color; draw.FramebufferDepthFormat=depth;
        draw.DepthTestEnabled=false; draw.ColorWriteMask=15;
        submit(); nearPixel(colors[color]);
        const uint32_t colorBpp=color==0?4:(color==1?3:2);
        PicaMemoryFillView fill{draw.RenderTargetNamespace,0x100000,0x100000+64*64*colorBpp,fills[color],0x201};
        Require(backend.SubmitPicaMemoryFill(fill,&error),"Native color fill failed");
        glBindFramebuffer(GL_READ_FRAMEBUFFER,backend.FindTarget(draw.RenderTargetNamespace,0x100000)->Framebuffer());
        TargetPixel(32,32,fillColors[color]);
        if (color!=0) {
            fill.Value=1;
            Require(!backend.SubmitPicaMemoryFill(fill,&error)&&!error.empty(),"Nonuniform packed fill was accepted");
            TargetPixel(32,32,fillColors[color]);
        }
        // Zero native depth must reject the fixture's depth .5, then all-ones permits it.
        const uint32_t depthBpp=depth==0?2:(depth==2?3:4);
        fill={draw.RenderTargetNamespace,0x200000,0x200000+64*64*depthBpp,0,0x201};
        Require(backend.SubmitPicaMemoryFill(fill,&error),"Native depth fill failed");
        draw.DepthTestEnabled=true; draw.DepthCompare=PicaCompareFunction::Less;
        submit(); TargetPixel(32,32,fillColors[color]);
        fill.Value=0xFFFFFFFF;
        Require(backend.SubmitPicaMemoryFill(fill,&error),"Native far depth fill failed");
        submit(); nearPixel(colors[color]);
    }
    PicaDisplayTransferView rgb;
    rgb.RenderTargetNamespace=draw.RenderTargetNamespace;
    rgb.InputPhysicalAddress=0x100000; rgb.OutputPhysicalAddress=0x300000;
    rgb.InputWidth=rgb.OutputWidth=rgb.InputHeight=rgb.OutputHeight=64;
    rgb.Flags=(4U<<8)|(1U<<12); // RGBA4 with alpha 4/15 -> opaque RGB8.
    Require(backend.SubmitPicaDisplayTransfer(rgb,&error),"RGB8 transfer conversion failed");
    glBindFramebuffer(GL_READ_FRAMEBUFFER,backend.FindDisplay(rgb.RenderTargetNamespace,0x300000)->Framebuffer());
    TargetPixel(32,32,{68,102,102,255});
}

static void TestPicaGpuCopies(Fast::Renderer3ds::PicaDrawView draw) {
    using namespace Fast::Renderer3ds;
    Mm3d::Android::PicaGlesBackend backend;
    std::string error;
    draw.RenderTargetNamespace=20;
    draw.FramebufferColorPhysicalAddress=0x100000; draw.FramebufferDepthPhysicalAddress=0x200000;
    draw.FragmentShaderSource=R"glsl(#version 450
layout(location=0) out vec4 pica_color;
void main() { pica_color=gl_FragCoord.x<32.0?vec4(1,0,0,1):vec4(0,1,0,1); }
)glsl";
    const auto submit=[&] {
        if (!backend.SubmitPicaDraw(draw,&error)) throw std::runtime_error("GPU copy draw: "+error);
    };
    const auto transfer=[&](const PicaDisplayTransferView& operation) {
        if (!backend.SubmitPicaDisplayTransfer(operation,&error)) throw std::runtime_error("GPU copy: "+error);
    };
    const auto pixel=[&](std::array<unsigned char,4> expected) {
        glBindFramebuffer(GL_READ_FRAMEBUFFER,backend.FindTarget(draw.RenderTargetNamespace,
            draw.FramebufferColorPhysicalAddress)->Framebuffer());
        TargetPixel(32,32,expected);
    };
    const auto reject=[&](bool result) { Require(!result&&!error.empty(),"Invalid GPU copy request accepted"); };
    submit();
    PicaDisplayTransferView capture;
    capture.RenderTargetNamespace=20; capture.CompletionId=77; capture.AfterDrawSubmissionId=1;
    capture.InputPhysicalAddress=capture.OutputPhysicalAddress=0x100000;
    capture.InputWidth=capture.OutputWidth=capture.InputHeight=capture.OutputHeight=64;
    capture.RenderTargetCapture=true;
    transfer(capture);
    // Replays are immutable, even after the live target is overwritten.
    draw.FragmentShaderSource=R"glsl(#version 450
layout(location=0) out vec4 pica_color;
void main() { pica_color=vec4(0,0,1,1); }
)glsl";
    submit(); transfer(capture);
    auto bad=capture; bad.OutputPhysicalAddress+=4; reject(backend.SubmitPicaDisplayTransfer(bad,&error));
    bad=capture; bad.InputPhysicalAddress=bad.OutputPhysicalAddress=0x300000;
    reject(backend.SubmitPicaDisplayTransfer(bad,&error)); // Same producer, different surface.
    // Another namespace may use identical addresses and producer IDs.
    draw.RenderTargetNamespace=21; submit();
    capture.RenderTargetNamespace=21; transfer(capture);
    Require(backend.CapturedTargetCount()==2,"GPU namespaces/replays were merged");
    PicaTextureCopyReference reference{77,1,0x100000,64*64*4};
    std::array<PicaTextureView,2> textures;
    for (uint8_t slot=0;slot<2;++slot) {
        textures[slot].Slot=slot; textures[slot].Width=textures[slot].Height=64;
        textures[slot].PhysicalAddress=0x100000; textures[slot].CopyReferences={&reference,1};
    }
    textures[0].NativeWrapS=2; // Repeat: UV 1.25 reads red.
    textures[1].NativeWrapS=0; textures[1].MinLinear=textures[1].MagLinear=true; // Clamp: green.
    draw.FramebufferColorPhysicalAddress=0x300000; draw.FramebufferDepthPhysicalAddress=0x400000;
    draw.Textures=textures;
    draw.FragmentShaderSource=R"glsl(#version 450
layout(set=0,binding=1) uniform sampler2D pica_texture0;
layout(set=0,binding=2) uniform sampler2D pica_texture1;
layout(location=0) out vec4 pica_color;
void main() {
    vec4 a=texture(pica_texture0,vec2(1.25,0.5));
    vec4 b=texture(pica_texture1,vec2(1.25,0.5));
    pica_color=vec4(a.r,b.g,a.b,1);
}
)glsl";
    draw.RenderTargetNamespace=20; submit(); pixel({255,255,0,255});
    draw.RenderTargetNamespace=21; submit(); pixel({0,0,255,255});
    draw.RenderTargetNamespace=20;
    reference.ByteCount-=4; reject(backend.SubmitPicaDraw(draw,&error)); reference.ByteCount+=4;
    reference.AfterDrawSubmissionId=2; reject(backend.SubmitPicaDraw(draw,&error)); reference.AfterDrawSubmissionId=1;
    textures[0].Width=32; reject(backend.SubmitPicaDraw(draw,&error)); textures[0].Width=64;
    textures[0].NativeFormat=1; reject(backend.SubmitPicaDraw(draw,&error)); textures[0].NativeFormat=0;
    textures[0].NativeType=2; reject(backend.SubmitPicaDraw(draw,&error)); textures[0].NativeType=0;
    textures[0].MaxMipLevel=1; reject(backend.SubmitPicaDraw(draw,&error)); textures[0].MaxMipLevel=0;
    // A tiled image transfer also creates an immutable, sampleable producer.
    auto tiled=capture; tiled.RenderTargetNamespace=20; tiled.RenderTargetCapture=false;
    tiled.CompletionId=78; tiled.OutputPhysicalAddress=0x500000; tiled.Flags=32;
    transfer(tiled); // The live source is now blue.
    reference={78,1,0x500000,64*64*4};
    for (auto& texture : textures) texture.PhysicalAddress=0x500000;
    submit(); pixel({0,0,255,255});
    reject(backend.SubmitPicaDisplayTransfer(tiled,&error)); // No duplicate producer publication.
    Require(backend.SetPinnedPicaTextureCopies({&reference,1},&error),"Pinning GPU copy failed");
    Require(backend.CapturedTargetCount()==1,"Unpinned GPU versions survived pruning");
    submit(); pixel({0,0,255,255});
    const PicaTextureCopyReference invalidPin{};
    reject(backend.SetPinnedPicaTextureCopies({&invalidPin,1},&error));
    submit(); pixel({0,0,255,255}); // Rejected pin update preserves ownership.
    Require(backend.SetPinnedPicaTextureCopies({},&error),"Unpinning GPU versions failed");
    Require(backend.CapturedTargetCount()==0,"Unpinned GPU copies leaked");
    reject(backend.SubmitPicaDraw(draw,&error));
    bad=tiled; bad.InputPhysicalAddress=0x600000; bad.CompletionId=79;
    reject(backend.SubmitPicaDisplayTransfer(bad,&error)); // Missing sources never complete silently.
    Require(backend.ResetPicaState(&error),"GPU copy reset failed");
    Require(backend.CapturedTargetCount()==0,"Reset retained GPU copy state");
}
