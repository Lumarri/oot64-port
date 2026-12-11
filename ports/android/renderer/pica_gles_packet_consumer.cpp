// SPDX-License-Identifier: GPL-3.0-or-later
#include "pica_gles_packet_consumer.h"
#include "oot3d_native_pica_vulkan_bridge.h"
#include <utility>

namespace Mm3d::Android {
using namespace Oot3dNativeGame;
PicaGlesPacketConsumer::PicaGlesPacketConsumer(Oot3dPicaPhysicalMemoryView memory,
        PicaGlesBackend& backend, uint64_t targetNamespace)
    : queue_(std::move(memory)), backend_(backend), namespace_(targetNamespace) {}

bool PicaGlesPacketConsumer::SubmitDrawPacket(const Oot3dPicaDrawPacket& packet, std::string* error) {
    if (error) error->clear();
    const auto fail=[&](const std::string& message) {
        faulted_=true;
        if (error) *error=message;
        return false;
    };
    if (faulted_) return fail("PICA packet consumer requires recreation after failed work");
    std::string detail;
    if (!queue_.SubmitDrawPacket(packet,&detail)) return fail("PICA resource capture: "+detail);
    auto draws=queue_.TakePendingDraws();
    if (draws.size()!=1) return fail("PICA synchronous draw queue did not contain one draw");
    auto& draw=draws.front();
    for (const auto& resource : draw.Resources) {
        if (resource.Kind==Oot3dPicaResourceKind::Texture) textureBytes_+=resource.ResolvedBytes().size();
        else vertexBytes_+=resource.ResolvedBytes().size();
    }
    Oot3dPicaVulkanDrawPlan plan;
    if (!BuildOot3dPicaVulkanDrawPlanAndConsumeResources(draw,plan,&detail,&shaders_))
        return fail("PICA draw plan: "+detail);
    if (!SubmitOot3dPicaVulkanDrawPlan(backend_,plan,&detail,namespace_))
        return fail("PICA GLES submission: "+detail);
    ++submittedDraws_;
    return true;
}
bool PicaGlesPacketConsumer::SubmitInterruptAfterGpuWork(Oot3dPicaInterruptId interrupt, std::string* error) {
    if (error) error->clear();
    if (faulted_ || submittedDraws_==0 || interrupts_.size()>=128) {
        if (error) *error="PICA interrupt has no accepted draw or its queue is unavailable";
        faulted_=true;
        return false;
    }
    // Like the upstream GL completion contract: payloads have been copied and
    // ordered GL work accepted; this acknowledges submission, not GPU idle.
    interrupts_.push_back(interrupt);
    return true;
}
std::vector<Oot3dPicaInterruptId> PicaGlesPacketConsumer::TakePendingInterrupts() {
    auto result=std::move(interrupts_); interrupts_.clear(); return result;
}
}
