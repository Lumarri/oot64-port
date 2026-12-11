// SPDX-License-Identifier: GPL-3.0-or-later
#include "ctr_pica_bridge.h"

namespace Mm3dAndroid {
using namespace Oot3dNativeGame;
namespace {
// Inspect the first list without ever claiming that a draw reached a GPU.
class DrawBoundarySink final : public Oot3dPicaPacketSink {
  public:
    explicit DrawBoundarySink(const CtrPicaRegisterBridge::DrawHandler& handler) : handler_(handler) {}
    nlohmann::json firstDraw=nullptr;
    uint64_t submittedDraws=0;
    std::vector<Oot3dPicaInterruptId> interrupts;
    bool SubmitHardwareRegisterWrite(const Oot3dPicaHardwareRegisterWrite&,std::string*) override {
        return true;
    }
    bool SubmitDrawPacket(const Oot3dPicaDrawPacket& draw,std::string* error) override {
        if (firstDraw.is_null()) firstDraw={{"command_address",draw.CommandListAddress},
            {"offset_words",draw.CommandListOffsetWords},{"indexed",draw.Indexed},
            {"vertex_program_words",draw.VertexShader.ProgramWordCount},
            {"vertex_swizzle_words",draw.VertexShader.SwizzleWordCount},
            {"geometry_program_words",draw.GeometryShader.ProgramWordCount}};
        if (handler_) {
            if (submittedDraws!=0) {
                if (error) *error="First-draw diagnostic refuses another draw in the same list";
                return false;
            }
            try {
                if (!handler_(draw,error)) return false;
                ++submittedDraws;
                return true;
            } catch (const std::exception& failure) {
                if (error) *error=failure.what();
                return false;
            }
        }
        if (error) *error="PICA draw requires the Android GLES consumer";
        return false;
    }
    bool SubmitInterruptAfterGpuWork(Oot3dPicaInterruptId interrupt,std::string* error) override {
        if (submittedDraws==0 || interrupts.size()>=128) {
            if (error) *error="PICA post-draw IRQ has no accepted draw or exceeds its limit";
            return false;
        }
        interrupts.push_back(interrupt);
        return true;
    }
  private:
    const CtrPicaRegisterBridge::DrawHandler& handler_;
};
}
bool CtrPicaRegisterBridge::WriteHardwareRegisters(uint32_t base,
        std::span<const uint32_t> values, std::span<const uint32_t> masks, std::string* error) {
    const bool ok=masks.empty()?frontend.WriteHardwareRegisters(base,values,error):
        frontend.WriteHardwareRegistersWithMask(base,values,masks,error);
    if (!ok) return false;
    ++registerRequests;
    if (!masks.empty()) ++maskedRequests;
    for (const auto& write:frontend.TakePendingWrites()) {
        if (frontend.ReadHardwareRegister(write.Offset)!=write.Value) {
            if (error) *error="PICA hardware register readback mismatch";
            return false;
        }
        if (writes.size()<256) writes.push_back({{"offset",write.Offset},
            {"physical_address",write.PhysicalAddress},{"value",write.Value}});
    }
    return true;
}
bool CtrPicaRegisterBridge::SubmitGspCommand(uint32_t control,
        const std::array<uint32_t,7>& parameters, std::span<const uint32_t> words,
        NativeA32CtrPicaSubmissionResult* result, std::string* error) {
    if (result) *result={};
    const auto id=control&0xffU;
    if (drawHandler && submittedDraws!=0) {
        if (error) *error="First-draw diagnostic stopped: later GSP work requires GPU/RAM coherence";
        return false;
    }
    // Shared guest memory is coherent with the CPU service implementation.
    // With no GPU-owned surfaces yet, the host can execute DMA, fills and
    // transfers itself and only then signal their completion interrupts.
    // PICA lists below have a sink that rejects every draw.
    if (id<acceptedCommands.size() && id!=uint32_t(Oot3dGspCommandId::SubmitCommandList)) {
        if (!frontend.SubmitGspCommand({control,parameters},words,error)) return false;
        ++acceptedCommands[id];
        return true;
    }
    if (id==uint32_t(Oot3dGspCommandId::SubmitCommandList)) {
        DrawBoundarySink sink(drawHandler);
        frontend.SetPacketSink(&sink);
        std::string decodeError;
        const bool decoded=frontend.SubmitGspCommand({control,parameters},words,&decodeError);
        frontend.SetPacketSink(nullptr);
        const size_t withheld=decoded?0:frontend.TakePendingInterrupts().size()+sink.interrupts.size();
        submittedDraws+=sink.submittedDraws;
        commandListDiagnostic={{"decoded_without_draw",decoded&&sink.submittedDraws==0},{"error",decodeError},
            {"command_list_decoded",decoded},{"submitted_draws",sink.submittedDraws},
            {"pica_register_writes",frontend.PendingRegisterWrites().size()},
            {"first_draw",sink.firstDraw},
            {"withheld_interrupts",withheld}};
        if (decoded) {
            drawInterrupts.insert(drawInterrupts.end(),sink.interrupts.begin(),sink.interrupts.end());
            ++acceptedCommands[id];
            return true;
        }
        // Failed lists never publish a completion, including partial lists
        // that requested an interrupt before reaching a draw.
        if (error) *error=decodeError;
    } else if (error) {
        *error="GSP command ID is unsupported";
    }
    rejected={{"control",control},{"command_id",id},
              {"parameters",parameters},{"command_words",words.size()}};
    return false;
}
bool CtrPicaRegisterBridge::SetFramebuffer(const NativeA32CtrPicaFramebuffer& fb, std::string*) {
    ++framebufferRequests;
    if (framebuffers.size()<32) framebuffers.push_back({{"screen",fb.Screen},
        {"active_buffer",fb.ActiveBuffer},{"left",fb.AddressLeft},{"right",fb.AddressRight},
        {"stride",fb.Stride},{"format",fb.Format},{"shown_buffer",fb.ShownBuffer}});
    return true;
}
bool CtrPicaRegisterBridge::SetLcdForceBlack(bool forceBlack, std::string*) {
    lcdBlack=forceBlack;
    ++lcdRequests;
    return true;
}
bool CtrPicaRegisterBridge::TakePendingInterrupts(std::vector<uint8_t>* interrupts, std::string* error) {
    if (!interrupts) {
        if (error) *error="PICA interrupt destination is null";
        return false;
    }
    interrupts->clear();
    for (const auto interrupt:frontend.TakePendingInterrupts())
        interrupts->push_back(static_cast<uint8_t>(interrupt));
    for (const auto interrupt:drawInterrupts) interrupts->push_back(static_cast<uint8_t>(interrupt));
    drawInterrupts.clear();
    publishedInterrupts+=interrupts->size();
    return true;
}
void CtrPicaRegisterBridge::SetCommandBufferReader(Oot3dNativePicaFrontend::CommandBufferReader reader) {
    frontend.SetCommandBufferReader([this,reader=std::move(reader)](uint32_t physical,uint32_t bytes,
            uint32_t* guest,std::vector<uint32_t>* words) {
        ++commandBufferReads;
        const bool ok=reader && reader(physical,bytes,guest,words);
        if (!ok) ++commandBufferReadFailures;
        if (commandBuffers.size()<64) commandBuffers.push_back({{"physical",physical},
            {"bytes",bytes},{"guest",ok?*guest:0},{"read",ok}});
        return ok;
    });
}
nlohmann::json CtrPicaRegisterBridge::Report() const {
    return {{"register_requests",registerRequests},{"masked_requests",maskedRequests},
        {"hardware_writes",frontend.HardwareWriteCount()},{"writes",writes},
        {"framebuffer_requests",framebufferRequests},{"framebuffers",framebuffers},
        {"frontend_accepted_commands_by_id",acceptedCommands},
        {"frontend_published_interrupts",publishedInterrupts},
        {"first_draw_handler_installed",bool(drawHandler)},{"submitted_draws",submittedDraws},
        {"command_list_diagnostic",commandListDiagnostic},
        {"command_buffer_reads",commandBufferReads},{"command_buffer_read_failures",commandBufferReadFailures},
        {"command_buffers",commandBuffers},
        {"lcd_requests",lcdRequests},{"lcd_black",lcdBlack},{"rejected_submission",rejected}};
}
bool CtrPicaRegisterBridge::VerifyContract() {
    CtrPicaRegisterBridge bridge;
    std::string error;
    const std::array<uint32_t,1> original{0xaabbccdd},value{0x12345678},mask{0x00ff00ff};
    if (!bridge.WriteHardwareRegisters(0x400400,original,{},&error) ||
        !bridge.WriteHardwareRegisters(0x400400,value,mask,&error) ||
        bridge.frontend.ReadHardwareRegister(0x400400)!=0xaa34cc78) return false;
    const std::array<uint32_t,2> invalidMasks{};
    if (bridge.WriteHardwareRegisters(0x400401,value,{},&error) ||
        bridge.WriteHardwareRegisters(0x400400,value,invalidMasks,&error) ||
        bridge.frontend.HardwareWriteCount()!=2) return false;
    NativeA32CtrPicaSubmissionResult result;
    if (!bridge.SubmitGspCommand(uint32_t(Oot3dGspCommandId::CacheFlush),{}, {},&result,&error))
        return false;
    error.clear();
    // A state-only list is real CPU frontend work and may complete. A draw
    // trigger must stop before any GPU completion is reported.
    if (!bridge.SubmitGspCommand(1,{}, {},&result,&error)) return false;
    // Upstream starts with IRQ auto-stop enabled and compare=0x12345678.
    // Disable auto-stop so the matching request is followed by the draw.
    const std::array<uint32_t,6> drawWords{0,0x000f0034,0x12345678,0x000f0010,1,0x000f022e};
    const std::array<uint32_t,7> drawParameters{0x14000000,24,0,0,0,0,0};
    result.MemoryFillDeferredToGpu=true;
    if (bridge.SubmitGspCommand(1,drawParameters,drawWords,&result,&error) || error.empty() ||
        bridge.commandListDiagnostic["first_draw"].is_null() ||
        bridge.commandListDiagnostic["withheld_interrupts"]!=1 ||
        result.MemoryFillDeferredToGpu) return false;
    std::vector<uint8_t> interrupts;
    return bridge.TakePendingInterrupts(&interrupts,&error) && interrupts.empty();
}
}
