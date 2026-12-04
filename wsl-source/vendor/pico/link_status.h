#ifndef MZ2500_PICO_LINK_STATUS_H
#define MZ2500_PICO_LINK_STATUS_H
#include "device_control.h"
namespace mzpico { namespace control {
enum LinkState : uint32_t {Disabled=0,NotStarted=1,Starting=2,Ready=3,Retiring=4,Failed=5,Stopped=6};
enum LinkStage : uint32_t {NoStage=0,ThreadStage=1,PipeCreateStage=2,SpawnStage=3,HandshakeStage=4,ReadStage=5,WriteStage=6,ProtocolStage=7,RetireStage=8,TimeoutStage=9};
enum LinkDetail : uint32_t {NativeErrorValid=1,ExitCodeValid=2,ForcedRetire=4,PreviousOutcomeUnknown=8,SettingsRestored=16};
struct LinkSnapshot {
    uint32_t state=NotStarted,stage=0,error=0,exit_code=0,details=0,generation=0,attempt=0;
};
struct LinkSettings {uint16_t port=0,delay=100;bool log=false;};
inline Bytes link_response(const Bytes& request,Code code,const LinkSnapshot& s,uint8_t flags=0){
    auto reply=response(request,code,flags,0,s.state,s.stage,s.error);
    reply.resize(48);put(reply,32,s.exit_code,4);put(reply,36,s.details,4);put(reply,40,s.generation,4);put(reply,44,s.attempt,4);return reply;
}
}}
#endif
