#pragma once
#include <algorithm>
#include <cmath>
#include <limits>

namespace preview {
inline constexpr double MinAnimationSpeed=.001;
inline constexpr double MaxAnimationSpeed=16;
// Round only numerical noise at an integer boundary. A fixed epsilon becomes
// smaller than division/multiplication error on long clips at unusual rates.
inline double animationFrame(double position,int fps) {
    const double frame=position*fps;
    const double rounded=std::round(frame);
    const double tolerance=std::min(.25,std::max(1e-8,std::abs(frame)*std::numeric_limits<double>::epsilon()*2));
    return std::abs(frame-rounded)<=tolerance?rounded:frame;
}
inline double animationEndFrame(double duration,int fps) {
    const double frames=animationFrame(duration,fps);
    const double nearest=std::round(frames);
    // glTF stores key times as float32. For example, a 36/30 s key reads as
    // 1.20000004768 s, which would otherwise add a second terminal pose.
    if (std::abs(frames-nearest)<.01 && double(float(nearest/fps))==duration) return nearest;
    return frames;
}
inline double animationSample(double position,double duration,bool stepped,int fps) {
    position=std::clamp(position,0.0,duration);
    if (!stepped || position>=duration) return position;
    return std::min(duration,std::floor(animationFrame(position,fps))/fps);
}
inline double animationStep(double position,double duration,int fps,int direction) {
    const double end=animationEndFrame(duration,fps);
    const double frame=position>=duration?end:animationFrame(position,fps);
    const double next=direction>0?std::floor(frame)+1:std::ceil(frame)-1;
    return next>=end?duration:std::clamp(next/fps,0.0,duration);
}
}
