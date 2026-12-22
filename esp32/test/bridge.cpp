// SPDX-License-Identifier: GPL-2.0-or-later
#include "engine.hpp"
#include <cassert>
#include <cstdio>
#include <vector>

using namespace dj;
constexpr uint32_t local = 0x0201fea9, device = 0x0301fea9;
const uint8_t mac[6] = {2,3,4,5,6,7};

struct Datagram {
    uint32_t dest;
    uint16_t port;
    Packet p;
};
struct Fake : Output {
    std::vector<Datagram> log;
    bool send(uint32_t addr, uint16_t port, const Packet& p) override {
        log.push_back({addr,port,p});
        return true;
    }
    int type(int t) const {
        int n = 0;
        for (auto& m : log) if (m.p.data[10] == t) ++n;
        return n;
    }
};

static void packets() {
    auto presence = announce(12,mac,local);
    assert(presence.data[37]==1 && presence.data[53]==0x64);
    Packet a = announce(7,mac,local);
    assert(header(a.data,a.size) && a.size == 50 && a.data[46] == 4 && a.data[47] == 2);
    assert(!memcmp(a.data+36,&local,4) && !memcmp(a.data+40,mac,6));
    for (int i=1; i<=4; ++i) {
        Packet b = beat(120,i);
        assert(b.size == 96 && read16(b.data+34) == 60 && b.data[10] == 0x28);
        assert(read32(b.data+36)==500 && read32(b.data+40)==1000);
        assert(read32(b.data+44)==500u*(5-i) && read32(b.data+52)==500u*(9-i));
        assert(read32(b.data+48)==2000 && read32(b.data+56)==4000);
        assert(read32(b.data+84)==0x100000 && read16(b.data+90)==12000);
        assert(b.data[92]==i && b.data[95]==4);
    }
    auto st = status(123.45,3,11,45,17,true,true);
    assert(st.size==284 && read16(st.data+34)==248 && st.data[33]==4);
    assert(st.data[0x89]==0xe4 && st.data[0x9e]==1 && st.data[0x9f]==1);
    assert(read16(st.data+0x92)==12345 && st.data[0xa6]==3);
    assert(read32(st.data+0xa0)==11 && read32(st.data+0xc8)==45);
    assert(read32(st.data+0x84)==17);
    auto sync = control(0x2a,0x10);
    assert(sync.size==44 && sync.data[39]==4 && sync.data[43]==0x10);
    auto ask = control(0x26);
    assert(ask.size==40 && ask.data[39]==4);
}

static void timeline() {
    Grid g;
    assert(!g.advance(0,{1,120,-0.5}));
    assert(g.within==4);
    assert(g.advance(250000,{1,120,0}) && g.within==1);
    assert(!g.advance(251000,{1,120,-0.001}));
    assert(!g.advance(252000,{1,120,0.004}));
    assert(!g.advance(900000,{1,120,1.30})); // skip late beats instead of bursts
    assert(g.advance(1250000,{1,120,2}) && g.within==3);
    assert(g.advance(1750000,{1,120,8}) && g.within==1);
    // 10 minutes with fractional tempo, irregular poll spacing and 20 ms lead.
    for (double bpm : {89.73, 120., 128.25, 173.17}) {
        Grid clock;
        int n = 0;
        for (Time t=0; t<600000000; t+=850+(t%407)) {
            double pos = (t+20000)*bpm/60000000.;
            if (clock.advance(t,{2,bpm,pos})) {
                ++n;
                assert(clock.within == n%4+1 && int((clock.count-1)%4)+1 == clock.within);
                assert(std::abs(t+20000 - n*60000000./bpm)<1300);
            }
        }
        assert(n == int(600020000*bpm/60000000.));
    }
}

static void master() {
    Role r;
    r.observe(0,true,0xff,19);
    assert(!r.tick(0));
    for (Time t=1000;t<10000000;t+=1000) {
        bool expected = t==600000 || t==2100000 || t==3600000;
        assert(r.tick(t)==expected);
    }
    assert(r.failed && !r.own && r.tries==3);
    r.request(10000000);
    assert(r.tick(10000000));
    assert(!r.own);
    r.observe(10100000,true,4,19);
    assert(r.own && !r.failed);
    r.observe(10200000,true,0xff,19);
    assert(!r.own && r.serial==20);
    assert(r.tick(99900000));
}

static void simulate() {
    Fake out;
    Bridge b;
    b.connect(0,local,0xffff,mac);
    for (int i=0;i<100;++i) b.tick(out,i*100000,{1,120,0});
    assert(out.log.empty());
    // Simulated player traffic is distinct from the virtual player's announcements.
    auto ad = announce(12,mac,device);
    ad.data[36]=1;
    memset(ad.data+12,0,20);
    memcpy(ad.data+12,"DJS-1000",8);
    auto state = status(120,1,1,1,1,false,false);
    state.data[33]=1;
    state.data[0x89]=0xd4;
    auto input = [&](Time now, uint16_t port, const Packet& packet) {
        b.receive(out,now,device,port,packet.data,packet.size);
    };
    b.connect(0,local,0xffff,mac);
    input(0,discovery,ad);
    b.tick(out,4000000,{0,120,8});
    b.tick(out,4000000,{1,NAN,8});
    assert(out.log.empty());
    for (Time t=4000000;t<=10000000;t+=1000) {
        if (t%1000000==0) input(t,discovery,ad);
        if (t>=7800000 && t%200000==0) input(t,updates,state);
        b.tick(out,t,{2,120,t/500000.});
    }
    assert(b.ready && b.sync && b.role.own && b.sent==4);
    assert(out.type(0x28)==4);
    for (const auto& m : out.log) {
        if (m.port==updates) assert(m.dest==device);
        else assert(m.dest==b.broadcast);
    }
    auto take = control(0x26);
    take.data[33]=take.data[39]=1;
    input(10010000,beats,take);
    assert(out.type(0x27)==0 && b.role.own);
    state.data[0x89] |= 0x20;
    input(10100000,updates,state);
    b.tick(out,10100000,{2,120,20.2});
    assert(!b.role.own && b.role.remote);
    b.tick(out,10700000,{2,120,21.4});
    assert(out.type(0x26)==1 && !b.role.own);
    state.data[0x9f]=4;
    input(10800000,updates,state);
    assert(b.role.own);
    b.tick(out,11000000,{0,120,22});
    assert(!b.ready && !b.role.own && b.stage==0);
    b.tick(out,16000000,{1,120,32});
    assert(!b.deck);
    input(16001000,discovery,ad);
    ad.data[36]=4;
    input(16002000,discovery,ad);
    assert(b.conflict && !b.ready);
    auto n = out.log.size();
    b.tick(out,17000000,{1,120,34});
    assert(n==out.log.size());
    b.connect(18000000,local,0xffff,mac);
    assert(!b.conflict && !b.deck && !b.ready);
}

static void linkOnlyClock() {
    Fake out;
    Bridge b;
    b.connect(0,local,0xffff,mac);
    auto ad = announce(12,mac,device);
    ad.data[36]=1;
    memcpy(ad.data+12,"DJS-1000",8);
    // Keep-alives only, no status or beat packets. Start in the middle of a bar.
    for (Time t=0;t<=13000000;t+=1000) {
        if (t%1000000==0) b.receive(out,t,device,discovery,ad.data,ad.size);
        b.tick(out,t,{2,120,t/500000.+2});
    }
    assert(b.ready && b.role.own && !b.fresh(13000000));
    assert(!b.beatRx && !b.statusRx && b.statusTx && out.type(0x2a)==3);
    assert(b.transmitting(13000000,{2,120,28}) && b.sent==11);
    int expected = 3; // first transmitted beat at 8s, Link index 18
    for (const auto& m : out.log) {
        if (m.port==updates) assert(m.p.data[0x9f]==0xff);
        if (m.p.data[10]==0x2a) assert(m.p.data[43]==0x10);
        if (m.p.data[10]!=0x28) continue;
        assert(m.p.data[92]==expected);
        expected = expected%4+1;
    }
    auto state = status(90,2,2,1,1,false,false);
    state.data[33]=target;
    state.data[0x89]=0xd4;
    b.receive(out,13000000,device,updates,state.data,state.size-1);
    assert(b.updatesRx==1 && !b.statusRx);
    state.put16(34,state.size); // full length rather than payload length
    b.receive(out,13000000,device,updates,state.data,0xa6);
    b.receive(out,13000000,device+1,updates,state.data,state.size);
    assert(!b.statusRx);
    b.receive(out,13000000,device,updates,state.data,state.size);
    assert(b.fresh(13000000) && b.statusRx==1 && b.statusTempo==90 && b.sync);
    auto incoming = beat(90,2);
    incoming.data[33]=target;
    incoming.data[84]=0xff; // not part of the 24-bit pitch
    b.receive(out,13000000,device,beats,incoming.data,incoming.size);
    assert(b.beatRx==1 && b.beatTempo==90 && b.lengthDiff==1);
    incoming.put16(90,0xffff);
    b.receive(out,13000000,device,beats,incoming.data,incoming.size);
    assert(!b.beatTempo);
    for (Time t=13001000;t<=15000000;t+=1000) b.tick(out,t,{2,120,t/500000.+2});
    assert(!b.fresh(15000000) && b.sent==15 && b.role.own);
    for (const auto& m : out.log) {
        if (m.p.data[10]==0x28) assert(read16(m.p.data+90)==12000);
    }
    assert(b.grid.within==1);
    b.tick(out,18000000,{2,120,38});
    assert(!b.ready && !b.role.own && !b.deck && b.sent==15);
}

static void malformed() {
    Fake out;
    Bridge b;
    for (auto port : {discovery, beats, updates}) {
        for (int type : {0, 2, 4, 6, 8, 10, 0x26, 0x28}) {
            for (size_t size=0; size<290; ++size) {
                b.connect(0,local,0xffff,mac);
                b.deck=device;
                std::vector<uint8_t> v(size,0);
                if (size>=11) { memcpy(v.data(),magic,10); v[10]=type; }
                if (size>=34) v[33]=1;
                b.receive(out,0,device,port,v.data(),size);
            }
        }
    }
    assert(out.log.empty());
}

int main(int argc, char**) {
    if (argc > 1) {
        auto write = [](const Packet& p) { std::fwrite(p.data, 1, p.size, stdout); };
        write(announce(12,mac,local));
        for (int i=1; i<=4; ++i) write(beat(128.25,i));
        write(status(128.25,3,19,23,7,true,true));
        return 0;
    }
    packets();
    timeline();
    master();
    simulate();
    linkOnlyClock();
    malformed();
    puts("PASS: packet offsets, 4 x 10 min virtual time, role handoff, loss, collisions, short frames");
}
