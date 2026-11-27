#include "LiveReadWire.h"
#include <cassert>
#include <cstring>
#include <iostream>
using namespace gdia::live;
int main(){
    WireRequest wire={};std::memcpy(wire.magic,"GDLIVE2",8);wire.protocol=2;wire.verb=2;wire.domain=3;wire.interval=250;wire.createdAt=100;
    std::strcpy(wire.requestId,"11111111-1111-1111-1111-111111111111");
    std::strcpy(wire.sessionId,"22222222-2222-2222-2222-222222222222");
    Request request;assert(DecodeWire(wire,sizeof wire,request));assert(request.verb==Verb::Snapshot&&request.domain==Domain::Inventory);
    wire.verb=6;assert(!DecodeWire(wire,sizeof wire,request));wire.verb=2;
    wire.domain=99;assert(!DecodeWire(wire,sizeof wire,request));wire.domain=3;
    assert(!DecodeWire(wire,sizeof wire-1,request));wire.requestId[36]='x';assert(!DecodeWire(wire,sizeof wire,request));wire.requestId[36]=0;
    Result result;result.error=Error::SessionMismatch;
    auto json=EncodeWire(request,result,"22222222-2222-2222-2222-222222222222","",{},"33333333-3333-3333-3333-333333333333","");
    assert(json.find("session_mismatch")!=std::string::npos);
    std::cout<<"native read wire: all assertions passed\n";
}
