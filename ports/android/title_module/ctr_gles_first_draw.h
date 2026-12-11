// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "ctr_pica_bridge.h"
#include "egl_probe_context.h"
#include "pica_gles_packet_consumer.h"

namespace Mm3dAndroid {
class FirstDrawSession final {
public:
    FirstDrawSession(const Oot3dNativeGame::Oot3dPicaPhysicalMemoryView&,CtrPicaRegisterBridge&);
    ~FirstDrawSession();
    uint64_t DrawCount() const { return consumer_->SubmittedDraws(); }
    nlohmann::json Report() const;
private:
    bool Submit(const Oot3dNativeGame::Oot3dPicaDrawPacket&,std::string* error);
    Mm3d::Android::EglProbeContext context_;
    Mm3d::Android::PicaGlesBackend backend_;
    std::unique_ptr<Mm3d::Android::PicaGlesPacketConsumer> consumer_;
    CtrPicaRegisterBridge& bridge_;
    Oot3dNativeGame::Oot3dPicaPhysicalMemoryView memory_;
    nlohmann::json image_=nullptr;
    uint64_t seededTargets_=0;
};
}
