// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "oot3d_native_a32_ctr_pica_bridge.h"
#include "oot3d_native_pica_frontend.h"
#include <nlohmann/json.hpp>

namespace Mm3dAndroid {
// Bounded bootstrap diagnostic. Memory commands use the CTR host's real CPU
// copies/fills; state-only PICA lists use the real frontend. Draws fail until
// a real GPU consumer is installed.
class CtrPicaRegisterBridge final : public Oot3dNativeGame::NativeA32CtrPicaBridge {
  public:
    bool WriteHardwareRegisters(uint32_t base, std::span<const uint32_t> values,
                                std::span<const uint32_t> masks, std::string* error) override;
    bool SubmitGspCommand(uint32_t control, const std::array<uint32_t, 7>& parameters,
                          std::span<const uint32_t> words,
                          Oot3dNativeGame::NativeA32CtrPicaSubmissionResult* result,
                          std::string* error) override;
    bool SetFramebuffer(const Oot3dNativeGame::NativeA32CtrPicaFramebuffer& framebuffer,
                        std::string* error) override;
    bool SetLcdForceBlack(bool forceBlack, std::string* error) override;
    bool TakePendingInterrupts(std::vector<uint8_t>* interrupts, std::string* error) override;
    nlohmann::json Report() const;
    void SetCommandBufferReader(Oot3dNativeGame::Oot3dNativePicaFrontend::CommandBufferReader reader);
    using DrawHandler=std::function<bool(const Oot3dNativeGame::Oot3dPicaDrawPacket&,std::string*)>;
    // First-draw diagnostic only. Handler must consume synchronously with EGL
    // current. Later GSP work is refused until full guest/GPU coherence exists.
    void SetFirstDrawHandler(DrawHandler handler) { drawHandler=std::move(handler); }
    static bool VerifyContract();

  private:
    Oot3dNativeGame::Oot3dNativePicaFrontend frontend;
    nlohmann::json writes=nlohmann::json::array();
    nlohmann::json framebuffers=nlohmann::json::array();
    nlohmann::json rejected=nullptr;
    nlohmann::json commandListDiagnostic=nullptr;
    nlohmann::json commandBuffers=nlohmann::json::array();
    uint64_t commandBufferReads=0,commandBufferReadFailures=0;
    uint64_t registerRequests=0, maskedRequests=0, framebufferRequests=0, lcdRequests=0;
    std::array<uint64_t,6> acceptedCommands{};
    uint64_t publishedInterrupts=0;
    bool lcdBlack=false;
    DrawHandler drawHandler;
    uint64_t submittedDraws=0;
    std::vector<Oot3dNativeGame::Oot3dPicaInterruptId> drawInterrupts;
};
}
