// SPDX-License-Identifier: GPL-3.0-or-later
// Bounded real title startup through upstream CTR services and scheduler.
#include "oot3d_native_a32_ctr_host.h"
#include "oot3d_native_a32_process_image.h"
#include "oot3d_native_compiled_functions.h"
#include "oot3d_native_direct_aot.h"
#include "oot3d_native_pica_submission.h"
#include "triaevum_title_plugin_loader.h"
#include "ctr_pica_bridge.h"
#ifdef MM3D_CTR_FIRST_DRAW
#include "ctr_gles_first_draw.h"
#endif
#include <nlohmann/json.hpp>
#include <algorithm>
#include <chrono>
#include <fstream>
#include <iostream>
#include <stdexcept>

namespace {
using namespace Oot3dNativeGame;
using Json=nlohmann::json;
void Require(bool condition,const std::string& error) { if (!condition) throw std::runtime_error(error); }
std::vector<uint8_t> Read(const char* path,size_t maximum) {
    std::ifstream file(path,std::ios::binary|std::ios::ate);
    const auto size=file.tellg();
    Require(file && size>0 && uint64_t(size)<=maximum,"Invalid private CTR startup input");
    std::vector<uint8_t> bytes(static_cast<size_t>(size));
    file.seekg(0);
    Require(bool(file.read(reinterpret_cast<char*>(bytes.data()),bytes.size())),"Incomplete CTR startup input");
    return bytes;
}
}
int main(int argc,char** argv) {
    if (argc!=5 && argc!=6) return 2;
    try {
        size_t parsed=0;
        const uint64_t target=argc==6?std::stoull(argv[5],&parsed):64;
        Require(target>=64 && target<=4096 && (argc==5 || parsed==std::string(argv[5]).size()),
                "SVC limit must be between 64 and 4096");
        ConfigureTitlePlugin(argv[1]);
        Require(Oot3dWholeAotPluginV2Available() && Oot3dWholeAotPluginObservesMemoryWrites(),"Title ABI unavailable");
        const auto code=Read(argv[2],8*1024*1024),encoded=Read(argv[3],128*1024);
        std::string error;
        const auto image=LoadNativeA32ProcessImageManifest(std::span<const uint8_t>(encoded),&error);
        Require(image.has_value(),error);
        Require(Mm3dAndroid::CtrPicaRegisterBridge::VerifyContract(),"PICA register bridge contract failed");
        Mm3dAndroid::CtrPicaRegisterBridge pica;
        NativeA32CtrHostConfig config;
        config.PicaBridge=&pica;
        config.ResourceLimitValues=image->ResourceLimitValues;
        config.ResourceCurrentValues=image->ResourceCurrentValues;
        config.LinearHeapBaseAddress=image->LinearHeapBaseAddress;
        config.LinearHeapSize=image->LinearHeapSize;
        config.HeapBaseAddress=image->HeapBaseAddress;
        config.HeapSize=image->HeapSize;
        config.RomFsImagePath=argv[4];
        config.RomFsImageOffset=image->RomFsImageOffset;
        config.RomFsImageSize=image->RomFsImageSize;
        config.SaveDataDirectory="./probe-savedata";
        config.RetainFullSvcHistory=true;
        config.FixedDateTimeMilliseconds=3517257600000ULL;
        NativeA32CtrHostServices host(std::move(config));
        // Early service diagnostic only. The production MM3D observer/patch
        // registry remains mandatory before integrating the full game host.
        constexpr oot3d::recomp::a32::Registry noObservers{};
        NativeA32Process process(noObservers,host);
        process.SetManualCompiledFunctionsEnabled(false);
        process.SetTimingEnabled(true);
        Require(MountNativeA32ProcessImage(process,*image,std::span<const uint8_t>(code),&error),error);
        std::vector<Oot3dPicaPhysicalMemoryRegion> picaRegions{
            {0x20000000,image->LinearHeapBaseAddress,image->LinearHeapSize}};
        for (const auto& region:image->SystemRegions)
            if (region.Name=="ctr_vram") picaRegions.push_back({0x18000000,region.Address,region.MappedSize});
        Oot3dPicaPhysicalMemoryView picaMemory(process.Memory(),std::move(picaRegions));
        pica.SetCommandBufferReader([&picaMemory](uint32_t physical,uint32_t bytes,
                uint32_t* guest,std::vector<uint32_t>* words) {
            return picaMemory.ReadCommandBuffer(physical,bytes,guest,words);
        });
#ifdef MM3D_CTR_FIRST_DRAW
        Mm3dAndroid::FirstDrawSession graphics(picaMemory,pica);
#endif
        ResetOot3dCompiledFunctionStats();
        const auto started=std::chrono::steady_clock::now();
        const uint64_t maximumBlocks=std::min<uint64_t>(64000000,target*65536);
        const uint32_t maximumCalls=static_cast<uint32_t>(target*32);
        NativeA32ProcessRunResult result{};
        bool arbiterCreated=false;
        unsigned calls=0;
        constexpr uint32_t maximumVblanks=120;
        uint32_t vblanks=0,clockWakeups=0;
        uint64_t refreshRemainder=0,nextRefresh=0,hidSamples=0,accelerometerSamples=0,gyroscopeSamples=0;
        bool refreshPending=false;
        const auto scheduleRefresh=[&] {
            refreshRemainder+=268111856ULL;
            nextRefresh+=refreshRemainder/60;
            refreshRemainder%=60;
        };
        scheduleRefresh();
        std::string boundary="limits";
        while (calls<maximumCalls) {
            if (process.TimingStats().WholeAotBlocksConsumed>=maximumBlocks ||
                std::chrono::steady_clock::now()-started>std::chrono::seconds(30)) break;
            result=process.Run(16384,1);
            ++calls;
            if (!arbiterCreated && host.SvcEventCount()==1 && !host.SvcEvents().empty()) {
                const auto& event=host.SvcEvents().front();
                arbiterCreated=event.Immediate==0x21 && event.Handled &&
                    process.PrimaryThreadState().r[0]==0 && process.PrimaryThreadState().r[1]!=0;
            }
            if (result.Kind==NativeA32ProcessRunKind::Faulted) { boundary="fault"; break; }
            if (result.Kind==NativeA32ProcessRunKind::Terminated) { boundary="terminated"; break; }
#ifdef MM3D_CTR_FIRST_DRAW
            if (graphics.DrawCount()!=0) { boundary="first_draw"; break; }
#endif
            if (host.SvcEventCount()>=target) { boundary="svc_limit"; break; }
            if (result.Kind==NativeA32ProcessRunKind::Waiting) {
                // Headless diagnostic clock, following upstream's order:
                // finite sleeps, neutral HID samples, guest dispatch, vblank.
                // These are virtual refreshes, never measured display frames.
                if (refreshPending) {
                    if (!host.SignalVBlank(process.Memory())) {
                        boundary="vblank_failure";
                        result.Error="Diagnostic vblank could not be delivered";
                        break;
                    }
                    ++vblanks;
                    refreshPending=false;
                    scheduleRefresh();
                    continue;
                }
                if (vblanks>=maximumVblanks) { boundary="clock_limit"; break; }
                const auto current=host.SystemTicks();
                if (current>nextRefresh) { boundary="clock_overshoot"; break; }
                const auto wake=host.NextSleepWakeTick();
                if (wake && *wake<=nextRefresh) {
                    host.AdvanceSystemTicks(*wake>current?*wake-current:0);
                    ++clockWakeups;
                    continue;
                }
                host.AdvanceSystemTicks(nextRefresh-current);
                const NativeA32HidState neutral{};
                const auto hid=host.AdvanceHidToCurrentTick(process.Memory(),neutral);
                if (hid.Status==NativeA32CtrHidUpdateStatus::Failed) {
                    boundary="hid_failure";
                    result.Error="Neutral diagnostic HID sample could not be written";
                    break;
                }
                hidSamples+=hid.SamplesWritten;
                accelerometerSamples+=hid.AccelerometerSamplesWritten;
                gyroscopeSamples+=hid.GyroscopeSamplesWritten;
                host.AdvanceIrToCurrentTick(process.Memory(),{});
                refreshPending=true;
            }
        }
        Json events=Json::array();
        bool allHandled=true;
        for (const auto& event:host.SvcEvents()) {
            allHandled=allHandled&&event.Handled;
            events.push_back({{"svc",event.Immediate},{"pc",event.Pc},{"thread",event.ThreadId},
                              {"handled",event.Handled},{"name",event.Name}});
        }
        const auto stats=GetOot3dCompiledFunctionStats();
        Json threads=Json::array();
        for (uint32_t id=0;id<process.ThreadCount();++id) {
            const auto* state=process.ThreadState(id);
            threads.push_back({{"id",id},{"pc",state?state->r[15]:0},
                               {"status",unsigned(process.ThreadStatus(id))},
                               {"priority",process.ThreadPriority(id).value_or(255)},
                               {"entry",process.ThreadEntryAddress(id).value_or(0)},
                               {"argument",process.ThreadArgument(id).value_or(0)},
                               {"registers",state?Json(state->r):Json(nullptr)}});
        }
        const bool reachedBoundary=
#ifdef MM3D_CTR_FIRST_DRAW
            graphics.DrawCount()==1 && graphics.Report()["image_written"]==true && boundary=="first_draw";
#else
            host.SvcEventCount()>=target && boundary=="svc_limit";
#endif
        const bool pass=arbiterCreated && allHandled && reachedBoundary &&
            stats.WholeAotMemoryFaults==0 && stats.WholeAotUnsupportedExits==0 && host.FallbackPc()==0;
        Json report={{"title","mm3d"},{"scope","real_title_ctr_services_not_game_boot"},
            {"pass",pass},{"boundary",boundary},{"error",result.Error},{"pc",process.PrimaryThreadState().r[15]},
            {"arbiter_created",arbiterCreated},{"svc_count",host.SvcEventCount()},{"all_services_handled",allHandled},
            {"run_calls",calls},{"threads",process.ThreadCount()},{"thread_states",threads},
            {"requested_svc_limit",target},{"block_limit",maximumBlocks},
            {"exit_pc",result.Exit.pc},{"exit_kind",unsigned(result.Exit.kind)},{"exit_detail",result.Exit.detail},
            {"guest_ticks",host.SystemTicks()},{"pending_sleeps",host.PendingSleepCount()},
            {"neutral_diagnostic_input",true},{"diagnostic_vblanks",vblanks},
            {"vblank_limit",maximumVblanks},{"sleep_clock_wakeups",clockWakeups},
            {"hid_samples",hidSamples},{"accelerometer_samples",accelerometerSamples},
            {"gyroscope_samples",gyroscopeSamples},
            {"whole_aot_blocks",process.TimingStats().WholeAotBlocksConsumed},
            {"memory_faults",stats.WholeAotMemoryFaults},{"unsupported_exits",stats.WholeAotUnsupportedExits},
            {"fallback_pc",host.FallbackPc()},{"manual_oot_functions_enabled",false},
            {"mm3d_observers_installed",false},{"gpu_connected",false},
            {"pica_register_frontend_connected",true},{"pica_bridge_contract_verified",true},
            {"scheduler_yield_boundary_fix",true},
            {"pica",pica.Report()},{"events",events}};
#ifdef MM3D_CTR_FIRST_DRAW
        report["scope"]="real_title_first_pica_draw_offscreen_not_game_boot";
        report["gpu_connected"]=true;
        report["graphics"]=graphics.Report();
        report["presented_in_window"]=false;
#endif
        std::cout<<report.dump()<<'\n';
        return pass?0:1;
    } catch (const std::exception& error) {
        std::cerr<<"MM3D CTR probe: "<<error.what()<<'\n';
        return 1;
    }
}
