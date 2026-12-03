// .cube 1D/3D LUT parsing and interpolation. In 3D LUTs red varies fastest.
#pragma once
#include "Effect.h"
#include <filesystem>
#include <fstream>
#include <sstream>
#include <memory>
#include <mutex>
#include <map>
#include <iomanip>
namespace cf {
struct CubeLut {
    int size=0, size1d=0;
    Vec3 domainMin{0,0,0},domainMax{1,1,1};
    Vec3 domain1dMin{0,0,0},domain1dMax{1,1,1};
    std::vector<Vec3> samples, samples1d;
    Vec3 lookup(Vec3 c) const {
        auto coord=[](float v,float lo,float hi,int count) {return clampf((v-lo)/(hi-lo),0.0f,1.0f)*float(count-1);};
        if(size1d>=2 && samples1d.size()==size_t(size1d)) {
            auto sample=[&](float v,float lo,float hi,int channel) {
                float pos=coord(v,lo,hi,size1d); int a=int(pos), b=std::min(a+1,size1d-1);
                auto component=[&](int i) {const Vec3& p=samples1d[size_t(i)]; return channel==0?p.r:(channel==1?p.g:p.b);};
                return lerpf(component(a),component(b),pos-a);
            };
            c={sample(c.r,domain1dMin.r,domain1dMax.r,0),sample(c.g,domain1dMin.g,domain1dMax.g,1),sample(c.b,domain1dMin.b,domain1dMax.b,2)};
        }
        if(size<2 || samples.size()!=size_t(size)*size*size) return c;
        float x=coord(c.r,domainMin.r,domainMax.r,size), y=coord(c.g,domainMin.g,domainMax.g,size), z=coord(c.b,domainMin.b,domainMax.b,size);
        int x0=int(x),y0=int(y),z0=int(z),x1=std::min(x0+1,size-1),y1=std::min(y0+1,size-1),z1=std::min(z0+1,size-1);
        auto at=[&](int r,int g,int b)->Vec3 {return samples[(size_t(b)*size+g)*size+r];};
        auto mix3=[](Vec3 a,Vec3 b,float t)->Vec3 {return {lerpf(a.r,b.r,t),lerpf(a.g,b.g,t),lerpf(a.b,b.b,t)};};
        Vec3 a=mix3(mix3(at(x0,y0,z0),at(x1,y0,z0),x-x0),mix3(at(x0,y1,z0),at(x1,y1,z0),x-x0),y-y0);
        Vec3 b=mix3(mix3(at(x0,y0,z1),at(x1,y0,z1),x-x0),mix3(at(x0,y1,z1),at(x1,y1,z1),x-x0),y-y0);
        return mix3(a,b,z-z0);
    }
};
inline bool parseCube(std::istream& input,CubeLut& out,std::string& error) {
    CubeLut lut; std::string line; size_t lines=0;
    Vec3 domainMin{0,0,0},domainMax{1,1,1};
    bool oneRange=false,threeRange=false,seenData=false;
    while(std::getline(input,line)) {
        if(++lines>350200 || line.size()>4096) {error="LUT is too large";return false;}
        if(lines==1 && line.size()>=3 && (unsigned char)line[0]==0xef && (unsigned char)line[1]==0xbb && (unsigned char)line[2]==0xbf) line.erase(0,3);
        auto comment=line.find('#'); if(comment!=std::string::npos) line.erase(comment);
        std::istringstream ss(line); ss.imbue(std::locale::classic()); std::string token; if(!(ss>>token)) continue;
        if(token=="TITLE") continue;
        if(token=="LUT_1D_SIZE" || token=="LUT_3D_SIZE") {
            int& n=token=="LUT_1D_SIZE"?lut.size1d:lut.size;
            int maximum=token=="LUT_1D_SIZE"?65536:65;
            if(n || seenData || !(ss>>n) || n<2 || n>maximum) {error="Invalid LUT size or header order";return false;}
            if(token=="LUT_1D_SIZE") lut.samples1d.reserve(size_t(n));
            else lut.samples.reserve(size_t(n)*n*n);
            continue;
        }
        if(token=="DOMAIN_MIN" || token=="DOMAIN_MAX") {
            if(seenData){error="Domain must precede LUT data";return false;}
            Vec3& d=token=="DOMAIN_MIN"?domainMin:domainMax;
            if(!(ss>>d.r>>d.g>>d.b) || !std::isfinite(d.r)||!std::isfinite(d.g)||!std::isfinite(d.b)){error="Invalid LUT domain";return false;}
            continue;
        }
        if(token=="LUT_1D_INPUT_RANGE" || token=="LUT_3D_INPUT_RANGE") {
            float lo=0,hi=0;
            if(seenData || !(ss>>lo>>hi) || !std::isfinite(lo)||!std::isfinite(hi)||hi<=lo) {error="Invalid LUT input range";return false;}
            if(token=="LUT_1D_INPUT_RANGE") {lut.domain1dMin={lo,lo,lo};lut.domain1dMax={hi,hi,hi};oneRange=true;}
            else {lut.domainMin={lo,lo,lo};lut.domainMax={hi,hi,hi};threeRange=true;}
            continue;
        }
        if(!lut.size && !lut.size1d) {error="Missing LUT size or unsupported directive";return false;}
        seenData=true; std::istringstream first(token); first.imbue(std::locale::classic()); Vec3 v; char extra;
        if(!(first>>v.r) || first.get(extra) || !(ss>>v.g>>v.b) || (ss>>extra) || !std::isfinite(v.r)||!std::isfinite(v.g)||!std::isfinite(v.b)) {error="Invalid LUT value at line "+std::to_string(lines);return false;}
        if(lut.size1d && lut.samples1d.size()<size_t(lut.size1d)) lut.samples1d.push_back(v);
        else if(lut.size && lut.samples.size()<size_t(lut.size)*lut.size*lut.size) lut.samples.push_back(v);
        else {error="Too many LUT entries";return false;}
    }
    if((!lut.size && !lut.size1d) || (lut.size1d && lut.samples1d.size()!=size_t(lut.size1d)) || (lut.size && lut.samples.size()!=size_t(lut.size)*lut.size*lut.size)) {error="Wrong number of LUT entries";return false;}
    // DOMAIN applies to the input of the first stage; a shaper feeds a 3D LUT
    // whose default input domain is 0..1. Resolve's per-stage ranges override it.
    if(lut.size1d && !oneRange) {lut.domain1dMin=domainMin;lut.domain1dMax=domainMax;}
    if(lut.size && !threeRange && !lut.size1d) {lut.domainMin=domainMin;lut.domainMax=domainMax;}
    auto valid=[](Vec3 a,Vec3 b) {return b.r>a.r && b.g>a.g && b.b>a.b;};
    if((lut.size1d && !valid(lut.domain1dMin,lut.domain1dMax)) || (lut.size && !valid(lut.domainMin,lut.domainMax))) {error="Invalid LUT domain range";return false;}
    out=std::move(lut); error.clear(); return true;
}
inline bool readCube(const std::string& path,CubeLut& out,std::string& error) {
    try {auto filePath=std::filesystem::u8path(path); std::error_code ec; auto bytes=std::filesystem::file_size(filePath,ec); if(ec || bytes>32u*1024u*1024u) {error="LUT is missing or larger than 32 MB";return false;} std::ifstream file(filePath,std::ios::binary); if(!file) {error="Cannot open LUT file";return false;} return parseCube(file,out,error);}
    catch(const std::exception& e){error=e.what();return false;}
}
inline std::shared_ptr<const CubeLut> cachedCube(const std::string& path) {
    if(path.empty()) return {};
    struct Entry {std::filesystem::file_time_type time; uintmax_t bytes; std::shared_ptr<CubeLut> lut;};
    static std::mutex mutex; static std::map<std::string,Entry> cache;
    std::error_code ec; auto p=std::filesystem::u8path(path); auto time=std::filesystem::last_write_time(p,ec); if(ec) return {};
    auto bytes=std::filesystem::file_size(p,ec); if(ec || bytes>32u*1024u*1024u) return {};
    std::lock_guard<std::mutex> lock(mutex); auto it=cache.find(path);
    if(it!=cache.end() && it->second.time==time && it->second.bytes==bytes) return it->second.lut;
    auto lut=std::make_shared<CubeLut>(); std::string error; if(!readCube(path,*lut,error)) {cache.erase(path); return {};}
    if(cache.size()>=8) cache.clear(); cache[path]={time,bytes,lut}; return lut;
}
struct CubeLook {
    float gainR,gainG,gainB,contrast,saturation,highlights,shadows,whites,blacks,vibrance,fade,invGamma;
    float hueCos,hueSin; bool hueActive;
    explicit CubeLook(const ParamSet& p) {
        float gain=std::exp2(p.f("exposure",0)), warmth=p.f("warmth",0), tint=p.f("tint",0);
        gainR=gain*(1+0.20f*warmth)*std::exp2(p.f("redGain",0));
        gainG=gain*(1+0.12f*tint)*std::exp2(p.f("greenGain",0));
        gainB=gain*(1-0.20f*warmth)*std::exp2(p.f("blueGain",0));
        contrast=std::exp2(p.f("contrast",0)); saturation=p.f("saturation",1);
        highlights=p.f("highlights",0); shadows=p.f("shadows",0); whites=p.f("whites",0); blacks=p.f("blacks",0);
        vibrance=p.f("vibrance",0); fade=p.f("fade",0); invGamma=1.0f/tmaxGamma(p.f("gamma",1));
        float angle=p.f("hue",0)*kPi/180.0f; hueActive=std::fabs(angle)>1e-6f; hueCos=std::cos(angle); hueSin=std::sin(angle);
    }
    static float tmaxGamma(float gamma) {return std::max(0.01f,gamma);}
    Vec3 apply(Vec3 c,const CubeLut* lut) const {
        if(lut) c=lut->lookup(c);
        c.r*=gainR; c.g*=gainG; c.b*=gainB;
        auto toneContrast=[&](float v) {
            if(v<=0.0f || contrast==1.0f) return v;
            if(v<0.18f) return 0.18f*std::pow(v/0.18f,contrast);
            if(v<1.0f) return 1.0f-0.82f*std::pow((1.0f-v)/0.82f,contrast);
            return v;
        };
        c.r=toneContrast(c.r); c.g=toneContrast(c.g); c.b=toneContrast(c.b);
        if(highlights!=0 || shadows!=0 || whites!=0 || blacks!=0) {
            float l=clampf(c.luminance(),0.0f,1.0f), sh=(1-l)*(1-l), hi=l*l;
            float tone=std::exp2(shadows*sh+highlights*hi+whites*smoothstepf(0.65f,1.0f,l));
            float lift=blacks*0.15f*(1.0f-smoothstepf(0.0f,0.5f,l));
            c.r=c.r*tone+lift; c.g=c.g*tone+lift; c.b=c.b*tone+lift;
        }
        if(invGamma!=1.0f) {
            auto gamma=[&](float v) {return std::copysign(std::pow(std::fabs(v),invGamma),v);};
            c.r=gamma(c.r); c.g=gamma(c.g); c.b=gamma(c.b);
        }
        if(hueActive) {
            float y=0.299f*c.r+0.587f*c.g+0.114f*c.b;
            float i=0.596f*c.r-0.274f*c.g-0.322f*c.b, q=0.211f*c.r-0.523f*c.g+0.312f*c.b;
            float ri=i*hueCos-q*hueSin, rq=i*hueSin+q*hueCos;
            c={y+0.956f*ri+0.621f*rq,y-0.272f*ri-0.647f*rq,y-1.106f*ri+1.703f*rq};
        }
        float l=c.luminance(), hi=std::max({c.r,c.g,c.b}), lo=std::min({c.r,c.g,c.b});
        float chroma=clampf((hi-lo)/std::max(0.001f,std::fabs(hi)),0.0f,1.0f);
        float sat=saturation*(1.0f+vibrance*(1.0f-chroma)*0.7f);
        c.r=lerpf(l,c.r,sat); c.g=lerpf(l,c.g,sat); c.b=lerpf(l,c.b,sat);
        if(fade!=0) {float lift=fade*0.12f; c.r=c.r*(1-lift)+lift; c.g=c.g*(1-lift)+lift; c.b=c.b*(1-lift)+lift;}
        return {nanGuard(c.r),nanGuard(c.g),nanGuard(c.b)};
    }
};
inline Vec3 cubeGrade(Vec3 c,const ParamSet& p,const CubeLut* lut) { return CubeLook(p).apply(c,lut); }
inline void applyCubeLut(Image& image,const ParamSet& p,const RenderContext&) {
    const auto lut=cachedCube(p.at("lutPath").text);
    if(!p.at("lutPath").text.empty() && !lut) return;
    const CubeLook look(p);
    image.forEach([&](Vec4& c,int,int) {if(c.a<=0) return; Vec3 v=look.apply(c.rgb(),lut.get());c.r=v.r;c.g=v.g;c.b=v.b;});
}
inline bool writeCube(const std::string& path,const ParamSet& p,std::string& error) {
    auto lut=cachedCube(p.at("lutPath").text);
    if(!p.at("lutPath").text.empty() && !lut) {error="Source LUT is missing or invalid";return false;}
    try {std::ofstream f(std::filesystem::u8path(path),std::ios::binary|std::ios::trunc); if(!f){error="Cannot write LUT file";return false;}
        const CubeLook look(p);
        f.imbue(std::locale::classic()); f<<"TITLE \"ChromaForge Custom\"\nLUT_3D_SIZE 17\nDOMAIN_MIN 0 0 0\nDOMAIN_MAX 1 1 1\n"<<std::fixed<<std::setprecision(7);
        for(int b=0;b<17;++b) for(int g=0;g<17;++g) for(int r=0;r<17;++r) {Vec3 v=look.apply({r/16.0f,g/16.0f,b/16.0f},lut.get());f<<v.r<<' '<<v.g<<' '<<v.b<<'\n';}
        if(!f){error="Error writing LUT file";return false;}return true;
    } catch(const std::exception& e){error=e.what();return false;}
}
} // namespace cf
