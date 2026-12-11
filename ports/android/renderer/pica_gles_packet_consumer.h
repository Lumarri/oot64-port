// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "pica_gles_backend.h"
#include "oot3d_native_pica_submission.h"
#include "oot3d_native_pica_vulkan_plan.h"

namespace Mm3d::Android {
// Synchronous diagnostic draw consumer. Collect its post-draw IRQs together with
// frontend state-only IRQs; CTR still owns CPU memory commands. Requires EGL current.
// A failure latches until this consumer is recreated; failed work cannot resume.
class PicaGlesPacketConsumer final : public Oot3dNativeGame::Oot3dPicaPacketSink {
public:
    PicaGlesPacketConsumer(Oot3dNativeGame::Oot3dPicaPhysicalMemoryView memory,
                           PicaGlesBackend& backend, uint64_t targetNamespace);
    bool SubmitHardwareRegisterWrite(const Oot3dNativeGame::Oot3dPicaHardwareRegisterWrite&,
                                      std::string*) override { return true; }
    bool SubmitDrawPacket(const Oot3dNativeGame::Oot3dPicaDrawPacket&, std::string* error) override;
    bool SubmitInterruptAfterGpuWork(Oot3dNativeGame::Oot3dPicaInterruptId, std::string* error) override;
    std::vector<Oot3dNativeGame::Oot3dPicaInterruptId> TakePendingInterrupts();
    uint64_t SubmittedDraws() const { return submittedDraws_; }
    uint64_t CapturedVertexBytes() const { return vertexBytes_; }
    uint64_t CapturedTextureBytes() const { return textureBytes_; }
    bool Faulted() const { return faulted_; }
private:
    Oot3dNativeGame::Oot3dNativePicaSubmissionQueue queue_;
    Oot3dNativeGame::Oot3dPicaVulkanShaderSourceCache shaders_;
    PicaGlesBackend& backend_;
    uint64_t namespace_, submittedDraws_=0, vertexBytes_=0, textureBytes_=0;
    bool faulted_=false;
    std::vector<Oot3dNativeGame::Oot3dPicaInterruptId> interrupts_;
};
}
