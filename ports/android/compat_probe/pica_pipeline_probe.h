// SPDX-License-Identifier: GPL-3.0-or-later
#include "pica_gles_packet_consumer.h"
#include "pica_synthetic_fixture.h"
#include <bit>

static void TestPicaPacketPipeline() {
    using namespace Oot3dNativeGame;
    using namespace nihstro;
    std::vector<uint8_t> memory(0x1000);
    const std::array<float,12> vertices{-1,-1,-0.5f,1, 3,-1,-0.5f,1, -1,3,-0.5f,1};
    std::memcpy(memory.data()+0x100,vertices.data(),sizeof(vertices));
    Oot3dPicaPhysicalMemoryView view({{0x20000000,0x14000000,memory.size()}},
        [&memory](uint32_t guest,size_t bytes)->std::span<const uint8_t> {
            if (guest<0x14000000 || uint64_t(guest-0x14000000)+bytes>memory.size()) return {};
            return std::span<const uint8_t>(memory).subspan(guest-0x14000000,bytes);
        });
    auto packet=Mm3d::Android::Test::Packet();
    Mm3d::Android::PicaGlesBackend backend;
    Mm3d::Android::PicaGlesPacketConsumer consumer(view,backend,30);
    std::string error;
    Oot3dNativePicaFrontend frontend(&consumer);
    std::vector<uint32_t> commands;
    const auto write=[&](uint16_t reg,uint32_t value) {
        commands.push_back(value); commands.push_back(0x000F0000U|reg);
    };
    commands=Mm3d::Android::Test::Commands(packet);
    const auto runList=[&] {
        return frontend.SubmitGspCommand({1,{0x14000800,static_cast<uint32_t>(commands.size()*4)}},commands,&error);
    };
    if (!runList()) throw std::runtime_error("GSP packet pipeline: "+error);
    const auto read=[&](std::array<unsigned char,4> expected) {
        const auto* target=backend.FindTarget(30,0x18000000);
        Require(target!=nullptr,"Packet pipeline did not create its decoded framebuffer");
        glBindFramebuffer(GL_READ_FRAMEBUFFER,target->Framebuffer());
        TargetPixel(32,32,expected);
    };
    read({0,255,0,255});
    Require(frontend.TakePendingInterrupts().empty() &&
            consumer.TakePendingInterrupts()==std::vector<Oot3dPicaInterruptId>{Oot3dPicaInterruptId::P3d} &&
            consumer.TakePendingInterrupts().empty(),
            "Successful frontend draw did not publish its ordered PICA interrupt");
    Require(consumer.SubmittedDraws()==1 && consumer.CapturedVertexBytes()==sizeof(vertices),
            "Packet pipeline did not capture and submit actual geometry bytes");
    // Same program, changed live uniforms: cached source must not freeze the payload.
    packet.VertexShader.FloatUniforms[0]={1,0,0,1};
    if (!consumer.SubmitDrawPacket(packet,&error)) throw std::runtime_error("Packet repeat: "+error);
    read({255,0,0,255});
    // Native texture bytes must be captured at submission, including same-address changes.
    packet.Registers[0x080]=1; packet.Registers[0x082]=(8U<<16)|8;
    packet.Registers[0x085]=0x20000200/8;
    for (uint16_t base : {0xC0,0xC8,0xD0,0xD8,0xF0,0xF8}) packet.Registers[base]=3U|(3U<<16);
    for (size_t offset=0x200;offset<0x300;offset+=4) {
        memory[offset]=255; memory[offset+3]=255; // Tiled constant red, A/B/G/R.
    }
    packet.VertexShader.FloatUniforms[0]={0,1,0,1}; // Texture must replace primary green.
    if (!consumer.SubmitDrawPacket(packet,&error)) throw std::runtime_error("Textured packet: "+error);
    read({255,0,0,255});
    for (size_t offset=0x200;offset<0x300;offset+=4) {
        memory[offset+1]=255; memory[offset+3]=0;
    }
    if (!consumer.SubmitDrawPacket(packet,&error)) throw std::runtime_error("Texture update: "+error);
    read({0,0,255,255});
    Require(consumer.CapturedTextureBytes()==512,"Packet pipeline did not capture texture payloads");
    // Invalid guest memory must stop before a later draw reaches GLES.
    commands.clear(); write(0x203,0x1000); write(0x22E,1); write(0x10,0x12345678);
    Require(!runList() && !error.empty() && consumer.Faulted(),
            "Invalid PICA memory was accepted");
    Require(frontend.TakePendingInterrupts().empty() && consumer.TakePendingInterrupts().empty(),
            "Failed frontend draw published a GPU interrupt");
    Require(consumer.SubmittedDraws()==4,"Failed packet was counted as GPU work");
    packet.Registers[0x203]=0x100;
    Require(!consumer.SubmitDrawPacket(packet,&error),"Failed PICA stream resumed without recreation");
    read({0,0,255,255});
}
