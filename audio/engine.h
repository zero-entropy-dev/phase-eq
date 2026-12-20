#pragma once
#include <math.h>
#include <stdint.h>
#include <stddef.h>
#include <float.h>

// One instance per stream. The control thread prepares coefficients. The audio
// thread owns the delay lines and swaps banks only at a block boundary.
namespace phase {
constexpr unsigned MaxChannels=8, MaxBands=16, MaxProfileBytes=16+24*MaxBands;
struct Band { double hz, db, q; };
struct Profile {
    unsigned count;
    double trim;
    Band bands[MaxBands];
};
struct Section { double b0,b1,b2,a2; }; // normalized a1 equals b1
struct Plan {
    double gain;
    unsigned count;
    Section filters[MaxBands];
};
inline bool prepare(Plan& out, const Profile& p, unsigned rate) {
    if(rate<44100 || rate>192000 || p.count>MaxBands || !(p.trim>=-(12.*MaxBands+2) && p.trim<=6)) return false;
    Plan plan={pow(10.,p.trim/20.),0,{}};
    for(unsigned i=0;i<p.count;++i) {
        const Band b=p.bands[i];
        if(!(b.hz>=20 && b.hz<=20000 && b.db>=-12 && b.db<=12 && b.q>=.25 && b.q<=10))return false;
        if(!b.db)continue;
        const double w=6.283185307179586*b.hz/rate, a=pow(10.,b.db/40.);
        const double alpha=sin(w)/(2*b.q), inv=1/(1+alpha/a);
        plan.filters[plan.count++]={(1+alpha*a)*inv,-2*cos(w)*inv,(1-alpha*a)*inv,(1-alpha/a)*inv};
    }
    out=plan;
    return true;
}
struct Delay { double u,v; };
struct Bank {
    Plan plan;
    Delay z[MaxChannels][MaxBands];
    double sample(double x,unsigned ch) {
        x*=plan.gain;
        for(unsigned i=0;i<plan.count;++i) {
            auto& d=z[ch][i];
            const auto& f=plan.filters[i];
            const double y=f.b0*x+d.u;
            d.u=f.b1*(x-y)+d.v;
            d.v=f.b2*x-f.a2*y;
            x=y;
        }
        return x;
    }
    void flushTiny(unsigned channels) {
        for(unsigned c=0;c<channels;++c)for(unsigned i=0;i<plan.count;++i) {
            auto& d=z[c][i];
            if(fabs(d.u)<1e-28)d.u=0;
            if(fabs(d.v)<1e-28)d.v=0;
        }
    }
};
// Turns a peak down instead of letting Windows cut it off. It acts on the sample that
// would pass full scale, so it adds no delay. All channels move together, which keeps
// the stereo image still. A steady tone holds one gain, so only its onset is bent.
struct Limiter {
    double gain, rise;
    unsigned hold, held;
    void init(unsigned rate) {
        gain=1;held=0;
        hold=rate/40; // Half a cycle at 20 Hz. Any shorter and deep bass would ripple.
        rise=1-exp(-1/(.15*rate));
    }
    // Flat sound is never limited, only let go of.
    double next(double peak,bool flat) {
        if(!flat && peak*gain>1){gain=1/peak;held=hold;}
        else if(gain<1) {
            if(!flat && peak*gain>.98)held=hold; // Still needed. Letting go would pump.
            else if(held)--held;
            else if((gain+=(1-gain)*rise)>1-1e-6)gain=1;
        }
        return gain;
    }
};
struct Engine {
    Bank bank[2];
    Limiter limiter;
    unsigned channels, length, left, active;
    bool init(unsigned rate,unsigned ch,const Profile& p) {
        Plan plan;
        if(!ch || ch>MaxChannels || !prepare(plan,p,rate))return false;
        channels=ch;length=rate/50;active=0;left=0;
        bank[0]={plan,{}};
        limiter.init(rate);
        return true;
    }
    bool flat() const {return !left && !bank[active].plan.count && bank[active].plan.gain==1.;}
    void reset() {
        // A discontinuity discards history, but keeps the newest settings.
        if(left)active=1-active;
        left=0;
        bank[active]=Bank{bank[active].plan,{}};
        limiter.gain=1;limiter.held=0;
    }
    static unsigned common(const Plan& current,const Plan& next) {
        unsigned shared=0;
        while(shared<current.count && shared<next.count){
            const auto& a=current.filters[shared];
            const auto& b=next.filters[shared];
            if(a.b0!=b.b0 || a.b1!=b.b1 || a.b2!=b.b2 || a.a2!=b.a2)break;
            ++shared;
        }
        return shared;
    }
    // Both banks stay warm during the fade. Swap their roles and complement
    // the ramp to retrace it from the last sample, at the same rate.
    bool update(const Plan& next) {
        const auto& current=bank[active];
        const unsigned shared=common(current.plan,next);
        if(shared==next.count && shared==current.plan.count && next.gain==current.plan.gain){
            if(left){
                left=length-left;
                if(left)active=1-active;
            }
            return true;
        }
        auto& target=bank[1-active];
        if(left){
            // A duplicate destination supersedes any deferred third plan.
            return next.count==target.plan.count && next.gain==target.plan.gain &&
                common(target.plan,next)==next.count;
        }
        target={next,{}};
        // A common prefix has the same input history up to the preamp ratio.
        // After the first different filter even identical sections have different inputs.
        const double ratio=next.gain/current.plan.gain;
        for(unsigned c=0;c<channels;++c)for(unsigned i=0;i<shared;++i){
            const auto& d=current.z[c][i];
            target.z[c][i]={d.u*ratio,d.v*ratio};
        }
        left=length;
        return true;
    }
    void process(const float* src,float* dst,unsigned frames) {
        if(flat() && limiter.gain==1){
            // Flat has no tail. Keep the finite-sample guarantee even in place.
            const size_t count=size_t(frames)*channels;
            if(!src){for(size_t i=0;i<count;++i)dst[i]=0.f;}
            else for(size_t i=0;i<count;++i)dst[i]=isfinite(src[i])?src[i]:0.f;
            return;
        }
        for(unsigned i=0;i<frames;++i) {
            const double weight=left?double(length-left+1)/length:0.;
            double frame[MaxChannels],peak=0;
            for(unsigned c=0;c<channels;++c) {
                // One non-finite input would otherwise poison the recursive state forever.
                const float in=src?*src++:0.f;
                const double x=isfinite(in)?in:0.;
                double y=bank[active].sample(x,c);
                if(left)y+=weight*(bank[1-active].sample(x,c)-y);
                frame[c]=fabs(y)<=FLT_MAX?y:0.;
                peak=fmax(peak,fabs(frame[c]));
            }
            const double gain=limiter.next(peak,flat());
            for(unsigned c=0;c<channels;++c)*dst++=float(frame[c]*gain);
            if(left && !--left)active=1-active;
        }
        bank[active].flushTiny(channels);
        if(left)bank[1-active].flushTiny(channels);
    }
};
}
