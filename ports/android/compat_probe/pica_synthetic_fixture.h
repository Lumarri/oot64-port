// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "oot3d_native_pica_frontend.h"
#include "nihstro/shader_bytecode.h"
#include <bit>

namespace Mm3d::Android::Test {
inline constexpr std::array<float,12> Positions{-1,-1,-0.5f,1, 3,-1,-0.5f,1, -1,3,-0.5f,1};
inline Oot3dNativeGame::Oot3dPicaDrawPacket Packet() {
    using namespace nihstro;
    Oot3dNativeGame::Oot3dPicaDrawPacket packet;
    packet.Registers[0x200]=0x20000000/8;
    packet.Registers[0x201]=15; packet.Registers[0x203]=0x100;
    packet.Registers[0x205]=0x10100000; packet.Registers[0x228]=3;
    packet.Registers[0x113]=15; packet.Registers[0x107]=0xF00;
    packet.Registers[0x102]=3; packet.Registers[0x116]=3;
    packet.Registers[0x11C]=0x18010000/8; packet.Registers[0x11D]=0x18000000/8;
    packet.Registers[0x11E]=(1U<<24)|(63U<<12)|64;
    packet.Registers[0x041]=packet.Registers[0x043]=0x440000;
    packet.Registers[0x06D]=1;
    packet.Registers[0x04F]=2; packet.Registers[0x050]=0x03020100; packet.Registers[0x051]=0x0B0A0908;
    packet.Registers[0x2BD]=3;
    SwizzlePattern swizzle{0U}; swizzle.dest_mask=15;
    for (uint8_t i=0;i<4;++i) swizzle.SetSelectorSrc1(i,static_cast<SwizzlePattern::Selector>(i));
    packet.VertexShader.Swizzles[0]=swizzle.hex; packet.VertexShader.SwizzleWordCount=1;
    const auto mov=[](int output,SourceRegister source) {
        Instruction instruction{0U}; instruction.opcode=OpCode::Id::MOV;
        instruction.common.dest=DestRegister::MakeOutput(output); instruction.common.src1=source;
        return instruction.hex;
    };
    packet.VertexShader.Program[0]=mov(0,SourceRegister::MakeInput(0));
    packet.VertexShader.Program[1]=mov(1,SourceRegister::MakeFloat(0));
    Instruction end{0U}; end.opcode=OpCode::Id::END;
    packet.VertexShader.Program[2]=end.hex; packet.VertexShader.ProgramWordCount=3;
    packet.VertexShader.FloatUniforms[0]={0,1,0,1};
    return packet;
}
inline std::vector<uint32_t> Commands(const Oot3dNativeGame::Oot3dPicaDrawPacket& packet) {
    std::vector<uint32_t> commands;
    const auto write=[&](uint16_t reg,uint32_t value) {
        commands.push_back(value); commands.push_back(0x000F0000U|reg);
    };
    for (uint16_t reg=0;reg<packet.Registers.size();++reg)
        if (packet.Registers[reg]) write(reg,packet.Registers[reg]);
    write(0x2CB,0);
    for (size_t i=0;i<packet.VertexShader.ProgramWordCount;++i) write(0x2CC,packet.VertexShader.Program[i]);
    write(0x2D5,0);
    for (size_t i=0;i<packet.VertexShader.SwizzleWordCount;++i) write(0x2D6,packet.VertexShader.Swizzles[i]);
    write(0x2C0,0x80000000U);
    for (int i=3;i>=0;--i) write(0x2C1,std::bit_cast<uint32_t>(packet.VertexShader.FloatUniforms[0][i]));
    write(0x34,0); write(0x20,0x12345678);
    write(0x22E,1); write(0x10,0x12345678);
    return commands;
}
}
