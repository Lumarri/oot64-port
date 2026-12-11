// SPDX-License-Identifier: GPL-3.0-or-later
// Equal-priority handoff must survive returning to the caller after one SVC.
#include "oot3d_native_a32_process.h"
#include <nlohmann/json.hpp>
#include <array>
#include <iostream>
#include <stdexcept>

namespace {
using namespace Oot3dNativeGame;
namespace A32=oot3d::recomp::a32;
class ProtocolHost final : public NativeA32HostServices {
  public:
    std::vector<uint32_t> order;
    bool workerDone=false;
    NativeA32HostResult HandleSvc(uint32_t svc,A32::GuestState&,NativeA32Memory&,
                                  NativeA32HostContext& context) override {
        order.push_back(context.ThreadId);
        if (svc==0x0a && context.ThreadId==0) {
            if (workerDone) return {NativeA32HostAction::Terminate,std::nullopt,0,{},false};
            NativeA32HostResult result{NativeA32HostAction::Resume,0x1000,0,{},false};
            result.Yield=true;
            return result;
        }
        if (svc==3 && context.ThreadId!=0) {
            if (context.ThreadId==1) workerDone=true;
            return {NativeA32HostAction::Terminate,std::nullopt,0,{},false};
        }
        return {NativeA32HostAction::Fault,std::nullopt,svc,"Unexpected scheduler contract service"};
    }
};
nlohmann::json Run(uint32_t budget) {
    static constexpr std::array<A32::PackedOp,2> ops{{
        {0xef00000a,A32::EncodeMetadata(A32::Opcode::Svc,A32::Condition::Al)},
        {0xef000003,A32::EncodeMetadata(A32::Opcode::Svc,A32::Condition::Al)}}};
    static const std::array<A32::Block,2> blocks{{{0x1000,&ops[0],1},{0x1010,&ops[1],1}}};
    static const A32::BlockShard shard{0x1000,0x1010,blocks.data(),2};
    const A32::Registry registry{&shard,1,nullptr,0};
    ProtocolHost host;
    NativeA32Process process(registry,host);
    const std::array<uint8_t,32> code{};
    std::string error;
    if (!process.MapRegion({"text",0x1000,code.size(),false,true,code},&error) ||
        !process.MapRegion({"data",0x2000,0x400,true,false,{}},&error) ||
        !process.CreatePrimaryThread({0x1000,0x7000,0x1000,0x9000,0x1000,0,0,0x10,0x03c00010,48},&error) ||
        process.CreateThread({0x1010,0,0x2200,0x10,0x03c00000,48},&error)!=1 ||
        process.CreateThread({0x1010,0,0x2400,0x10,0x03c00000,50},&error)!=2)
        throw std::runtime_error(error);
    NativeA32ProcessRunResult result{};
    uint32_t calls=0;
    do {
        result=process.Run(1024,budget);
        ++calls;
    } while (calls<32 && result.Kind==NativeA32ProcessRunKind::Yielded);
    const std::vector<uint32_t> expected{0,1,0,2};
    const bool pass=result.Kind==NativeA32ProcessRunKind::Terminated && host.order==expected;
    return {{"transition_budget",budget},{"pass",pass},{"order",host.order},
            {"calls",calls},{"error",result.Error}};
}
}
int main() {
    try {
        nlohmann::json cases=nlohmann::json::array();
        bool pass=true;
        for (const uint32_t budget:{1,2,7,64}) {
            auto result=Run(budget);
            pass=pass&&result["pass"].get<bool>();
            cases.push_back(std::move(result));
        }
        std::cout<<nlohmann::json{{"scope","synthetic_scheduler_no_rom"},{"pass",pass},
                                 {"cases",cases}}.dump()<<'\n';
        return pass?0:1;
    } catch(const std::exception& error) {
        std::cerr<<error.what()<<'\n';
        return 1;
    }
}
