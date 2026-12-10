#pragma once

#include <QColor>
#include <QString>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <map>
#include <tuple>
#include <vector>

namespace inspection {
struct PartBounds {
    QString id;
    std::array<double,6> box;

    double span() const {
        const double size=(box[1]-box[0])+(box[3]-box[2])+(box[5]-box[4]);
        return std::isfinite(size)?size:-1;
    }
};

inline std::map<QString,std::array<double,3>> explosionOffsets(const std::vector<PartBounds>& parts,
        const double* scene,double extent) {
    std::map<QString,std::array<double,3>> offsets;
    for(const auto& part:parts) offsets.emplace(part.id,std::array<double,3>{});
    if(parts.size()<2 || extent<=0 || !std::isfinite(extent)) return offsets;

    std::array<double,3> sceneSpan{};
    std::array<int,3> axes{0,1,2};
    for(int i=0;i<3;++i) sceneSpan[i]=(scene[2*i+1]-scene[2*i])/extent;
    std::stable_sort(axes.begin(),axes.end(),[&](int a,int b) { return sceneSpan[a]>sceneSpan[b]; });

    struct Projection {
        const QString* id;
        std::array<double,3> center{},half{},offset{};
        double weight;
    };
    std::vector<Projection> layout;
    layout.reserve(parts.size());
    for(const auto& part:parts) {
        if(part.span()<0) continue;
        Projection item{&part.id,{},{},{},0};
        for(int i=0;i<3;++i) {
            item.half[i]=(part.box[2*i+1]-part.box[2*i])/extent*.5;
            item.center[i]=(part.box[2*i]-scene[2*i])/extent+item.half[i]-sceneSpan[i]*.5;
            item.offset[i]=item.center[i]*.24;
        }
        item.weight=std::max(.025,std::sqrt(item.half[axes[0]]*item.half[axes[1]]));
        layout.push_back(item);
    }

    constexpr double gap=.018, travel=.35;
    const auto separate=[&](Projection& a,Projection& b) {
        std::array<double,2> penetration{},delta{};
        for(int i=0;i<2;++i) {
            const int axis=axes[i];
            delta[i]=(b.center[axis]+b.offset[axis])-(a.center[axis]+a.offset[axis]);
            penetration[i]=a.half[axis]+b.half[axis]+gap-std::abs(delta[i]);
            if(penetration[i]<=1e-8) return false;
        }
        // Use the nearest open direction in the model's broad plane. A small
        // detail yields more than the large surface it overlaps.
        const int shortest=penetration[0]<penetration[1]?0:1;
        const int axis=axes[shortest];
        const double sign=delta[shortest]<0?-1:1, required=penetration[shortest];
        const double roomA=travel+sign*a.offset[axis], roomB=travel-sign*b.offset[axis];
        const double moveA=std::min(roomA,required*b.weight/(a.weight+b.weight));
        const double moveB=std::min(roomB,required-moveA);
        const double shiftA=std::min(roomA,required-moveB);
        a.offset[axis]=std::clamp(a.offset[axis]-sign*shiftA,-travel,travel);
        b.offset[axis]=std::clamp(b.offset[axis]+sign*moveB,-travel,travel);
        return shiftA+moveB>1e-8;
    };

    struct Sweep { double left,right; size_t index; };
    std::vector<Sweep> sweep(layout.size());
    const int axis=axes[0];
    // Bounds sampled at the start of each pass keep the sweep ordered while
    // separation moves the current pair. The next pass sees newly close pairs.
    int pairBudget=250000;
    for(int pass=0;pass<16 && pairBudget>0;++pass) {
        for(size_t i=0;i<layout.size();++i) {
            const auto& item=layout[i];
            const double center=item.center[axis]+item.offset[axis];
            sweep[i]={center-item.half[axis],center+item.half[axis],i};
        }
        std::sort(sweep.begin(),sweep.end(),[](const auto& a,const auto& b) {
            return std::tie(a.left,a.index)<std::tie(b.left,b.index);
        });
        bool moved=false;
        for(size_t i=0;i<sweep.size() && pairBudget>0;++i)
            for(size_t j=i+1;j<sweep.size() && sweep[j].left<sweep[i].right+gap && pairBudget>0;++j) {
                --pairBudget;
                moved=separate(layout[sweep[i].index],layout[sweep[j].index]) || moved;
            }
        if(!moved) break;
    }
    for(auto& item:layout) {
        for(auto& value:item.offset) value*=extent;
        offsets.at(*item.id)=item.offset;
    }
    return offsets;
}

inline std::map<QString,QColor> partColors(std::vector<PartBounds>& parts,const double* scene,double extent) {
    constexpr std::array<QRgb,16> palette{
        0x56839a,0xb18a50,0x737e52,0xa86273,0x6a608b,0x4b8b7b,0xa16549,0x687078,
        0x8c975a,0x4d608a,0xb18280,0x636347,0x8b6a9c,0x446969,0xb29c72,0x8a575b};
    constexpr int grid=8;
    std::array<uint16_t,grid*grid*grid> cells{};
    std::array<int,palette.size()> usage{};
    std::map<QString,QColor> colors;
    const bool hasExtent=extent>0 && std::isfinite(extent);

    // Let large surfaces set the context for the smaller details laid over them.
    std::stable_sort(parts.begin(),parts.end(),[](const auto& a,const auto& b) { return a.span()>b.span(); });
    for(const auto& part:parts) {
        std::array<int,6> box{};
        if(hasExtent && part.span()>=0) for(int axis=0;axis<3;++axis) {
            const auto cell=[&](double value) { return int(std::clamp(value*grid,0.0,double(grid-1))); };
            box[2*axis]=cell((part.box[2*axis]-scene[2*axis])/extent-.015);
            box[2*axis+1]=cell((part.box[2*axis+1]-scene[2*axis])/extent+.015);
        }
        const auto visit=[&](auto action) {
            for(int z=box[4];z<=box[5];++z)
                for(int y=box[2];y<=box[3];++y)
                    for(int x=box[0];x<=box[1];++x)
                        action(cells[(z*grid+y)*grid+x]);
        };
        uint16_t nearby=0;
        visit([&](uint16_t cell) { nearby|=cell; });
        // The fixed grid bounds work even when every component is coincident.
        // Favor separation from the closest neighboring hue and value first.
        const auto score=[&](int i) {
            int minimum=9*255*255, total=0;
            for(auto mask=nearby;mask;mask&=mask-1) {
                const int j=std::countr_zero(mask);
                const int r=qRed(palette[i])-qRed(palette[j]);
                const int g=qGreen(palette[i])-qGreen(palette[j]);
                const int b=qBlue(palette[i])-qBlue(palette[j]);
                const int distance=2*r*r+4*g*g+3*b*b;
                minimum=std::min(minimum,distance);
                total+=distance;
            }
            return std::tuple(minimum,total,-usage[i]);
        };
        int best=0;
        auto bestScore=score(best);
        for(int i=1;i<int(palette.size());++i) if(const auto candidate=score(i);candidate>bestScore) {
            best=i; bestScore=candidate;
        }
        ++usage[best];
        visit([&](uint16_t& cell) { cell|=uint16_t(1u<<best); });
        colors.emplace(part.id,QColor::fromRgb(palette[best]));
    }
    return colors;
}
}
