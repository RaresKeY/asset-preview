#include "file_document.h"
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>
#include <algorithm>
#include <cstdlib>
#include <limits>
#include <vector>

namespace FilePreview {
namespace {
QStringList lines(QString text) {
    text.replace("\r\n","\n");
    auto result=text.split('\n');
    if (text.endsWith('\n') || text.isEmpty()) result.removeLast();
    return result;
}
QVector<QStringView> lineViews(const QString& text) {
    QVector<QStringView> result;
    if (text.isEmpty()) return result;
    const QStringView view(text);
    qsizetype start=0;
    while (start<view.size()) {
        const qsizetype nl=view.indexOf(u'\n',start);
        if (nl<0) { result.append(view.sliced(start)); break; }
        const qsizetype end=(nl>start && view[nl-1]==u'\r')?nl-1:nl;
        result.append(view.sliced(start,end-start));
        start=nl+1;
    }
    return result;
}
QString patchPath(QString path) {
    path=path.section('\t',0,0);
    if(path.startsWith('"') && path.endsWith('"')) {
        // Git quotes non-ASCII UTF-8 bytes as octal escapes by default.
        const auto quoted=path.mid(1,path.size()-2).toUtf8(); QByteArray decoded;
        for(int i=0;i<quoted.size();++i) {
            if(quoted[i]!='\\' || i+1==quoted.size()) { decoded+=quoted[i]; continue; }
            const auto c=quoted[++i];
            if(c>='0' && c<='7') {
                int value=c-'0';
                for(int n=0;n<2 && i+1<quoted.size() && quoted[i+1]>='0' && quoted[i+1]<='7';++n) value=value*8+(quoted[++i]-'0');
                decoded+=char(value);
            } else decoded+=c=='t'?'\t':c=='n'?'\n':c=='r'?'\r':c;
        }
        path=QString::fromUtf8(decoded);
    }
    if (path.startsWith("a/") || path.startsWith("b/")) path.remove(0,2);
    return path;
}
}
bool isTextPath(const QString& path) {
    static const QSet<QString> extensions{
        "md","markdown","mdown","txt","text","rst","log","diff","patch",
        "json","jsonl","ndjson","yaml","yml","toml","ini","cfg","conf","csv","tsv",
        "xml","html","htm","css","scss","qss","svg","py","pyi","gd","gdshader",
        "tscn","tres","godot","glsl","vert","frag","h","hpp","hh","c","cc","cpp","cxx",
        "cs","rs","go","java","kt","swift","js","jsx","mjs","ts","tsx","sh","bash",
        "fish","zsh","sql","lua","cmake","env","gitignore","gitattributes","editorconfig"};
    const QFileInfo file(path);
    return extensions.contains(file.suffix().toLower()) ||
        QSet<QString>{"readme","license","licence","copying","changelog","dockerfile","containerfile","makefile","cmakelists.txt",".gitignore",".gitattributes",".editorconfig",".env"}.contains(file.fileName().toLower());
}
bool readText(const QString& path,QString& text,QString& error) {
    QFile file(path);
    if (!QFileInfo(path).isFile() || !file.open(QIODevice::ReadOnly)) { error="Cannot read text file: "+QFileInfo(path).fileName(); return false; }
    const auto bytes=file.read(MaxBytes+1);
    if (bytes.size()>MaxBytes) { error="Text preview exceeds 2 MiB"; return false; }
    if (bytes.contains('\0')) { error="Binary file cannot be previewed as text"; return false; }
    // This is a complete file buffer, so an unfinished final sequence is an
    // invalid save rather than a streaming decoder's pending next chunk.
    QStringDecoder decoder(QStringDecoder::Utf8,QStringConverter::Flag::Stateless);
    text=decoder(bytes);
    if (decoder.hasError()) { error="Text preview requires UTF-8"; return false; }
    if (text.count('\n')>MaxLines || std::any_of(text.cbegin(),text.cend(),[](QChar c) { return c.unicode()<32 && c!='\n' && c!='\r' && c!='\t'; })) {
        error="Text preview exceeds 20,000 lines or contains binary control characters"; return false;
    }
    for (const auto& line:QStringView(text).split('\n')) if (line.size()>16384) { error="Text preview line exceeds 16,384 characters"; return false; }
    return true;
}
QVector<Change> parsePatch(const QString& text) {
    QVector<Change> files;
    Change* current=nullptr;
    int old=0,next=0,oldLeft=0,nextLeft=0;
    bool inHunk=false,gitEntry=false;
    const QRegularExpression header("^@@ -(\\d+)(?:,(\\d+))? \\+(\\d+)(?:,(\\d+))? @@");
    const QRegularExpression gitHeader(R"re(^diff --git ("(?:\\.|[^"\\])*"|a/.*?) ("(?:\\.|[^"\\])*"|b/.*)$)re");
    const auto input=lines(text);
    for (int i=0;i<input.size();++i) {
        const auto& line=input[i];
        if (inHunk && (oldLeft>0 || nextLeft>0) && !line.isEmpty() && QString(" +-").contains(line[0])) {
            const auto kind=line[0];
            current->rows.append({kind,line.mid(1),kind=='+'?0:old++,kind=='-'?0:next++});
            if (kind!='+') --oldLeft;
            if (kind!='-') --nextLeft;
            if (kind=='+') ++current->added;
            if (kind=='-') ++current->removed;
            continue;
        }
        // Combined merge hunks have multiple before columns. A two-sided view
        // would omit those edits; preserve the complete patch in Source instead.
        if(line.startsWith("diff --cc ") || line.startsWith("diff --combined ") || line.startsWith("@@@")) return {};
        const auto match=header.match(line);
        if (match.hasMatch() && current) {
            bool valid=true;
            auto number=[&](int group,int fallback) {
                if(match.captured(group).isEmpty()) return qint64(fallback);
                bool ok=false; const auto value=match.captured(group).toLongLong(&ok);
                valid=valid && ok && value<std::numeric_limits<int>::max()-MaxLines;
                return value;
            };
            const auto a=number(1,0),b=number(3,0),ac=number(2,1),bc=number(4,1);
            if(!valid) { inHunk=false; current->rows.append({'@',"Unsupported hunk line range",0,0}); continue; }
            old=int(a); next=int(b); oldLeft=int(ac); nextLeft=int(bc);
            inHunk=true; current->rows.append({'@',line,0,0}); continue;
        }
        const auto git=gitHeader.match(line);
        if(git.hasMatch()) {
            files.append({patchPath(git.captured(1)),patchPath(git.captured(2)),{},0,0});
            current=&files.last(); gitEntry=true; inHunk=false; continue;
        }
        if (line.startsWith("--- ") && i+1<input.size() && input[i+1].startsWith("+++ ")) {
            const auto before=patchPath(line.mid(4)),after=patchPath(input[++i].mid(4));
            if(gitEntry && current) { current->before=before; current->after=after; }
            else { files.append({before,after,{},0,0}); current=&files.last(); }
            gitEntry=false; inHunk=false; continue;
        }
        if (line.startsWith("diff --git ")) { current=nullptr; inHunk=false; gitEntry=false; }
        if (current && line.startsWith("\\ No newline")) current->rows.append({'\\',line,0,0});
        if(current && (line.startsWith("old mode ") || line.startsWith("new mode ") || line.startsWith("new file mode ") ||
            line.startsWith("deleted file mode ") || line.startsWith("similarity index ") || line.startsWith("rename from ") ||
            line.startsWith("rename to ") || line.startsWith("copy from ") || line.startsWith("copy to ") ||
            line.startsWith("Binary files ") || line=="GIT binary patch")) current->rows.append({'@',line,0,0});
    }
    return files;
}
Change compare(const QString& before,const QString& after) {
    const auto a=lineViews(before),b=lineViews(after);
    const int n=int(a.size()),m=int(b.size());
    Change result;
    const bool newlineDiff=before.endsWith('\n')!=after.endsWith('\n');
    int prefix=0;
    while (prefix<n && prefix<m && a[prefix]==b[prefix]) ++prefix;
    const int na=n-prefix,nb=m-prefix;
    if (na==0 && nb==0) {
        result.rows.reserve(prefix+(newlineDiff?1:0));
        for (int i=0;i<prefix;++i) result.rows.append({' ',a[i].toString(),i+1,i+1});
    } else {
        // Myers keeps ordinary small edits precise. Bound the trace so a completely
        // rewritten file cannot monopolize the GUI or allocate a quadratic matrix.
        // Only a shared prefix is trimmed before Myers; trimming a shared suffix
        // can change tie-breaking between equal-cost minimal edit scripts.
        const int limit=std::min(na+nb,1200);
        // Step d>=1 only reads the d diagonals produced at step d-1, packed
        // contiguously at base d*(d-1)/2 instead of copying a full frontier array.
        std::vector<int> trace;
        int foundD=-1;
        if (na>0 && nb>0 && std::abs(na-nb)<=limit) {
            trace.push_back(0);
            auto runStep=[&](int d,auto&& equal) {
                const int prevBase=d*(d-1)/2,currBase=prevBase+d;
                trace.resize(currBase+d+1);
                const int* prev=trace.data()+prevBase;
                int* curr=trace.data()+currBase;
                for (int i=0;i<=d;++i) {
                    const int k=-d+2*i;
                    int x=(i==0 || (i!=d && prev[i-1]<prev[i]))?prev[i]:prev[i-1]+1;
                    int y=x-k;
                    while (x<na && y<nb && equal(x,y)) { ++x; ++y; }
                    curr[i]=x;
                    if (x>=na && y>=nb) return true;
                }
                return false;
            };
            const int directLimit=std::min(limit,15);
            for (int d=1;d<=directLimit;++d) {
                if (runStep(d,[&](int x,int y) { return a[prefix+x]==b[prefix+y]; })) { foundD=d; break; }
            }
            if (foundD<0 && limit>directLimit) {
                // Beyond tiny edits, intern unique lines once so Myers snake
                // comparisons stay exact integer equality checks.
                QHash<QStringView,int> ids;
                ids.reserve(std::max(na,nb)+std::min(na,nb)/4);
                std::vector<int> aid(na),bid(nb);
                int nextId=1;
                auto intern=[&](QStringView line) {
                    int& id=ids[line];
                    if (!id) id=nextId++;
                    return id;
                };
                for (int i=0;i<na;++i) aid[i]=intern(a[prefix+i]);
                for (int i=0;i<nb;++i) bid[i]=intern(b[prefix+i]);
                for (int d=directLimit+1;d<=limit;++d) {
                    if (runStep(d,[&](int x,int y) { return aid[x]==bid[y]; })) { foundD=d; break; }
                }
            }
        }
        if (foundD>=0) {
            result.rows.reserve((n+m+foundD)/2+(newlineDiff?1:0));
            int x=na,y=nb;
            for (int d=foundD;d>=1;--d) {
                const int* prev=trace.data()+d*(d-1)/2;
                const int k=x-y,i=(k+d)/2;
                const bool down=(i==0 || (i!=d && prev[i-1]<prev[i]));
                const int px=down?prev[i]:prev[i-1];
                const int py=px-(down?k+1:k-1);
                while (x>px && y>py) { result.rows.append({' ',a[prefix+x-1].toString(),prefix+x,prefix+y}); --x; --y; }
                if (x==px) { result.rows.append({'+',b[prefix+y-1].toString(),0,prefix+y}); --y; ++result.added; }
                else { result.rows.append({'-',a[prefix+x-1].toString(),prefix+x,0}); --x; ++result.removed; }
            }
            for (int i=prefix;i>0;--i) result.rows.append({' ',a[i-1].toString(),i,i});
            std::reverse(result.rows.begin(),result.rows.end());
        } else {
            int suffix=0;
            while (suffix<na && suffix<nb && a[n-1-suffix]==b[m-1-suffix]) ++suffix;
            result.rows.reserve(n+m-prefix-suffix+(newlineDiff?1:0));
            for (int i=0;i<prefix;++i) result.rows.append({' ',a[i].toString(),i+1,i+1});
            for (int i=prefix;i<n-suffix;++i) { result.rows.append({'-',a[i].toString(),i+1,0}); ++result.removed; }
            for (int i=prefix;i<m-suffix;++i) { result.rows.append({'+',b[i].toString(),0,i+1}); ++result.added; }
            for (int i=0;i<suffix;++i) result.rows.append({' ',a[n-suffix+i].toString(),n-suffix+i+1,m-suffix+i+1});
        }
    }
    if (newlineDiff) {
        result.rows.append({'@',after.endsWith('\n')?"Final newline added":"Final newline removed",0,0});
    }
    return result;
}
bool load(const QString& path,const QString& before,Document& document,QString& error) {
    Document next;
    if (!readText(path,next.text,error)) return false;
    if (!before.isEmpty()) {
        QString previous;
        if (!readText(before,previous,error)) return false;
        auto diff=compare(previous,next.text); diff.before=before; diff.after=path;
        next.changes.append(diff); next.patch=true;
    } else {
        const auto suffix=QFileInfo(path).suffix().toLower();
        next.markdown=QStringList{"md","markdown","mdown"}.contains(suffix);
        const bool gitPatch=next.text.startsWith("diff --git ") || next.text.startsWith("diff --cc ") || next.text.startsWith("diff --combined ");
        if(gitPatch) next.markdown=false;
        if (suffix=="diff" || suffix=="patch" || gitPatch || next.text.startsWith("--- ")) {
            next.changes=parsePatch(next.text); next.patch=!next.changes.isEmpty();
        }
    }
    document=std::move(next); return true;
}
}
