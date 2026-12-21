#include "preview_core.h"

// The page supplies four case-folded UTF-8 fields. Only the demo's fixed
// catalogue and the bounded search field enter this buffer.
namespace {
char buffer[2048];

struct Text {
    const char* data;
    int length;
    bool startsWith(Text prefix) const {
        if (length<prefix.length) return false;
        for (int i=0;i<prefix.length;++i)
            if (data[i]!=prefix.data[i]) return false;
        return true;
    }
    bool operator==(Text other) const {
        return length==other.length && startsWith(other);
    }
    bool contains(Text word) const {
        for (int i=0;i<=length-word.length;++i)
            if (Text{data+i,length-i}.startsWith(word)) return true;
        return false;
    }
};
}

extern "C" {
unsigned input() { return reinterpret_cast<unsigned>(buffer); }
unsigned capacity() { return sizeof(buffer); }

int rank(int nameEnd, int keyEnd, int metadataEnd, int end) {
    if (nameEnd<0 || keyEnd<=nameEnd || metadataEnd<=keyEnd ||
        end<metadataEnd || end>int(sizeof(buffer))) return -1;
    const Text name{buffer,nameEnd}, key{buffer+nameEnd+1,keyEnd-nameEnd-1};
    const Text identity{buffer,keyEnd}, searchable{buffer,metadataEnd};
    const Text phrase{buffer+metadataEnd,end-metadataEnd};
    return preview_core::searchRank(name,key,identity,searchable,phrase,[phrase](Text text) {
        int start=0;
        for (int i=0;i<=phrase.length;++i) {
            if (i<phrase.length && phrase.data[i]!=' ') continue;
            if (!text.contains({phrase.data+start,i-start})) return false;
            start=i+1;
        }
        return true;
    });
}

int columns(int width, int step, int covers) {
    return preview_core::overviewColumns(width,step<0 || step>8 ? 3 : step,false,false,covers);
}
int gap(int step) { return preview_core::tileGap(step,false); }
int projectColumns(int width, int count) { return preview_core::projectColumns(width,count,0); }
double fit(int w, int h, int iw, int ih) { return preview_core::fitScale(w,h,iw,ih); }
double zoom(double value, double factor) { return preview_core::zoomLevel(value,factor); }
double pan(double value, double extent, double anchor, double ratio) {
    return preview_core::anchoredPan(value,extent,anchor,ratio);
}
}
