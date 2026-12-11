// SPDX-License-Identifier: GPL-3.0-or-later
#include "ctr_gles_first_draw.h"
#include "pica_synthetic_fixture.h"
#include <cstring>
#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace {
using namespace Oot3dNativeGame;
void Require(bool ok,const std::string& message) { if (!ok) throw std::runtime_error(message); }
bool Submit(Mm3dAndroid::CtrPicaRegisterBridge& bridge,const std::vector<uint32_t>& words,std::string& error) {
    NativeA32CtrPicaSubmissionResult result;
    return bridge.SubmitGspCommand(1,{0x14000800,static_cast<uint32_t>(words.size()*4)},words,&result,&error);
}
}
int main() {
    try {
        Require(Mm3dAndroid::CtrPicaRegisterBridge::VerifyContract(),"Baseline CTR bridge contract failed");
        std::vector<uint8_t> linear(0x1000),vram(0x20000,255);
        const auto& positions=Mm3d::Android::Test::Positions;
        std::memcpy(linear.data()+0x100,positions.data(),sizeof(positions));
        const auto resetColor=[&] {
            for (size_t i=0;i<64*64*4;i+=4) {
                vram[i]=255; vram[i+1]=255; vram[i+2]=vram[i+3]=0; // Native blue A/B/G/R.
            }
        };
        resetColor();
        Oot3dPicaPhysicalMemoryView memory({{0x20000000,0x14000000,linear.size()},
                                           {0x18000000,0x1F000000,vram.size()}},
            [&](uint32_t guest,size_t size)->std::span<const uint8_t> {
                const auto view=[&](uint32_t base,const auto& bytes)->std::span<const uint8_t> {
                    if (guest<base || uint64_t(guest-base)+size>bytes.size()) return {};
                    return std::span<const uint8_t>(bytes).subspan(guest-base,size);
                };
                const auto first=view(0x14000000,linear);
                return first.empty()?view(0x1F000000,vram):first;
            });
        auto packet=Mm3d::Android::Test::Packet();
        packet.Registers[0x065]=3; packet.Registers[0x067]=(63U<<16)|31; // Draw only left half.
        const auto commands=Mm3d::Android::Test::Commands(packet);
        std::string error;
        {
            Mm3dAndroid::CtrPicaRegisterBridge bridge;
            Mm3dAndroid::FirstDrawSession graphics(memory,bridge);
            Require(Submit(bridge,commands,error),error);
            Require(graphics.DrawCount()==1 && graphics.Report()["image_written"]==true,
                    "Real bridge did not capture its synthetic draw");
            Require(graphics.Report()["uniform_guest_targets_seeded"]==1,"Initial guest framebuffer was not imported");
            std::vector<uint8_t> interrupts;
            Require(bridge.TakePendingInterrupts(&interrupts,&error) &&
                    interrupts==std::vector<uint8_t>{uint8_t(Oot3dPicaInterruptId::P3d)},
                    "Post-draw P3D did not reach the CTR bridge");
            NativeA32CtrPicaSubmissionResult result;
            Require(!bridge.SubmitGspCommand(5,{}, {},&result,&error) && !error.empty(),
                    "First-draw boundary allowed later GSP work");
            std::ifstream file("first-draw.ppm",std::ios::binary);
            std::string magic; int width=0,height=0,maximum=0;
            file>>magic>>width>>height>>maximum; file.get();
            const std::vector<uint8_t> rgb{std::istreambuf_iterator<char>(file),std::istreambuf_iterator<char>()};
            Require(magic=="P6" && width==64 && height==64 && maximum==255 && rgb.size()==64*64*3,
                    "Private capture is not a complete PPM");
            const auto color=[&](int x,int y) {
                const size_t i=(size_t(y)*width+x)*3;
                return std::array<uint8_t,3>{rgb[i],rgb[i+1],rgb[i+2]};
            };
            Require(color(16,32)==std::array<uint8_t,3>{0,255,0} &&
                    color(48,32)==std::array<uint8_t,3>{0,0,255},
                    "First capture did not preserve guest blue outside the green draw");
        }
        // Nonuniform native attachment contents are never replaced by a guessed clear.
        vram[4]=0;
        {
            Mm3dAndroid::CtrPicaRegisterBridge bridge;
            Mm3dAndroid::FirstDrawSession graphics(memory,bridge);
            Require(!Submit(bridge,commands,error) && error.find("Nonuniform initial PICA attachment")!=std::string::npos,
                    "Unsupported attachment import did not fail explicitly");
            Require(graphics.DrawCount()==0 && graphics.Report()["image_written"]==false,
                    "Failed import claimed a draw or image");
            std::vector<uint8_t> interrupts;
            Require(bridge.TakePendingInterrupts(&interrupts,&error) && interrupts.empty(),
                    "Rejected attachment import published P3D");
        }
        resetColor();
        // A partial list may draw once and then fail. Neither its early nor its
        // post-draw interrupt may escape as a successful list completion.
        {
            Mm3dAndroid::CtrPicaRegisterBridge bridge;
            Mm3dAndroid::FirstDrawSession graphics(memory,bridge);
            std::vector<uint32_t> partial{0,0x000F0034,0x12345678,0x000F0010};
            partial.insert(partial.end(),commands.begin(),commands.end());
            partial.insert(partial.end(),{1,0x000F022E});
            Require(!Submit(bridge,partial,error),"Two-draw list bypassed the first-draw boundary");
            Require(graphics.DrawCount()==1 && bridge.Report()["command_list_diagnostic"]["withheld_interrupts"]==2,
                    "Partial list did not account for accepted work and withheld interrupts");
            std::vector<uint8_t> interrupts;
            Require(bridge.TakePendingInterrupts(&interrupts,&error) && interrupts.empty(),
                    "Partial failed list published a completion");
        }
        std::cout<<"{\"scope\":\"synthetic_first_draw_bridge_not_game\",\"pass\":true,"
            "\"uniform_guest_seed_and_readback\":true,\"nonuniform_seed_rejected\":true,"
            "\"ctr_post_draw_irq\":true,\"partial_list_irqs_withheld\":true,"
            "\"stopped_before_later_gsp_work\":true,\"presented_in_window\":false}\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr<<"First-draw bridge contract: "<<error.what()<<'\n';
        return 1;
    }
}
