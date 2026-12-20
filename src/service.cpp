#include "chrome.h"
#include "quick_switcher.h"
#include "animation_time.h"
#include "inspection/part_previews.h"
#include "crash_log.h"
#include "registry_limits.h"
#include "codex_panel.h"
#include "agy_conversation.h"
#include "reference_editor.h"
#include <QBitArray>
#include <QDockWidget>
#include "service.h"
#include "desktop_entry.h"
#include "build_features.h"
#include <QFileOpenEvent>
#include "watch_paths.h"
#include "incoming_previews.h"
#include <QScopedValueRollback>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLineEdit>
#include <QBuffer>
#include <QtOpenGLWidgets/QOpenGLWidget>
#include "native_overlay.h"
#include "loading_label.h"
#include "material_graph.h"
#include "file_view.h"
#include "selection_view.h"
#include "preview_presentation.h"
#include "model_frame.h"
#include "inspection/paths.h"
#include "video_controls.h"
#include "fullscreen_notice.h"
#include "animation_controls.h"
#include "overview_grid.h"
#include <QSplitter>
#include "project_grid.h"
#include "thumbnail_job.h"
#include "project_identity.h"
#include <QTreeWidgetItemIterator>
#include <QInputDialog>
#include <QSlider>
#include "theme.h"
#include <QImageReader>
#include <QProcessEnvironment>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
#include "preview_combo.h"
#include <QDir>
#include <QDragEnterEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QLocalSocket>
#include <QLocale>
#include <QMimeData>
#include <QMenu>
#include <cmath>
#include <QMenuBar>
#include <QActionGroup>
#include <QClipboard>
#include <QContextMenuEvent>
#include <QCursor>
#include <QEnterEvent>
#include <QMouseEvent>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QWindow>
#include <QWheelEvent>
#include <QDateTime>
#include <QElapsedTimer>
#include <QDesktopServices>
#include <QMessageBox>
#include <QStandardPaths>
#include <QStyle>
#include <QToolBar>
#include <QTreeWidget>
#include <QInputDialog>
#include <QResizeEvent>
#include <QShowEvent>
#include <QToolButton>
#include <QTextDocument>
#include <QPainter>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSet>
#include <QSettings>
#include <QScreen>
#include <QScopeGuard>
#include "window_placement.h"
#include <QShortcut>
#include <QSignalBlocker>
#include "preview_status.h"
#include <QStandardItemModel>
#include <QTime>
#include <QUrl>
#include <QUuid>
#include "platform_compat.h"
#include "windows_job.h"
#include <algorithm>
#include <csignal>
#ifndef _WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif
#if defined(__GLIBC__)
#include <malloc.h>
#endif

namespace {
using preview::MaxMessage;
constexpr qsizetype MaxCloseActions = 32;
using preview::MaxPreviewRegistrations;
using preview::MaxProjects;
QJsonObject runtimeTiming;
QJsonObject success(QJsonObject data = {}) { data.insert("ok", true); return data; }
QJsonObject failure(const QString& error) { return {{"ok", false}, {"error", error}}; }
QJsonObject previewLimitReached() {
    return failure(QStringLiteral("Preview limit reached (%1)").arg(MaxPreviewRegistrations));
}
QString projectLimitMessage() {
    return QStringLiteral("Project limit reached (%1)").arg(MaxProjects);
}
QJsonObject projectLimitReached() {
    return failure(projectLimitMessage());
}
bool isValidRegistryId(QStringView value) {
    if (value.isEmpty() || value.size() > 64) return false;
    for (const QChar c : value) {
        const ushort u = c.unicode();
        if (!((u >= 'A' && u <= 'Z') || (u >= 'a' && u <= 'z') ||
              (u >= '0' && u <= '9') || u == '_' || u == '-'))
            return false;
    }
    return true;
}
bool overviewIncludes(const Service& service, const QString& id) {
    const auto it = service.entries.constFind(id);
    if (it == service.entries.cend()) return false;
    const auto project = (*it)->config.value(QLatin1StringView("project")).toString();
    if (!service.matchesProject(project, service.projectFilterId)) return false;
    return !service.overviewIncomingOnly || service.incomingEntryIds().contains(id);
}
QString validateProjectParentsBulk(const QJsonObject& projects, const QStringList& ids) {
    QSet<QString> parentsWithChildren;
    bool builtChildren = false;
    const auto kParent = QLatin1StringView("parent");
    for (const auto& id : ids) {
        const auto metadata = projects.value(id).toObject();
        const auto parentVal = metadata.value(kParent);
        if (parentVal.isUndefined()) continue;
        if (!parentVal.isString())
            return QStringLiteral("Project parent must be a project ID or an empty string");
        const auto parent = parentVal.toString();
        if (parent.isEmpty()) continue;
        const auto parentMeta = projects.value(parent);
        if (parent == id || !parentMeta.isObject())
            return QStringLiteral("Project parent must be a different existing project");
        if (!parentMeta[kParent].toString().isEmpty())
            return QStringLiteral("Groups belong directly to a top-level project");
        if (!builtChildren) {
            builtChildren = true;
            parentsWithChildren.reserve(projects.size());
            for (const auto& item : projects) {
                const auto p = item[kParent].toString();
                if (!p.isEmpty()) parentsWithChildren.insert(p);
            }
        }
        if (parentsWithChildren.contains(id))
            return QStringLiteral("A project containing groups cannot itself be a group");
    }
    return {};
}
QString compactTriangleCount(qint64 count) {
    const QLocale locale;
    constexpr char suffixes[]={'\0','K','M','B'};
    double value=double(count);
    int unit=0;
    while (value>=1000. && unit<3) { value/=1000.; ++unit; }
    if (!unit) return locale.toString(count);
    value=std::round(value*10.)/10.;
    if (value>=1000. && unit<3) { value/=1000.; ++unit; }
    return locale.toString(value,'f',value==std::floor(value)?0:1)+QLatin1Char(suffixes[unit]);
}
QString stamp(const QString& path) {
    return preview::fileStamp(path);
}
bool imagePath(const QString& path) {
    static const QSet<QString> formats{"png","jpg","jpeg","webp","bmp","tif","tiff","svg","exr","hdr"};
    return formats.contains(QFileInfo(path).suffix().toLower());
}
bool videoPath(const QString& path) {
    static const QSet<QString> formats{"mp4","m4v","mov","mkv","webm","avi","ogv","mpg","mpeg","wmv","gif"};
    return formats.contains(QFileInfo(path).suffix().toLower());
}
bool audioPath(const QString& path) {
    static const QSet<QString> formats{"wav","wave","mp3","flac","ogg","oga","opus","m4a","aac","aiff","aif","wma","ape"};
    return formats.contains(QFileInfo(path).suffix().toLower());
}
bool rasterHeader(const QString& path) {
    if (!QFileInfo(path).isFile()) return false;
#ifdef _WIN32
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) return false;
#else
    const int fd=::open(QFile::encodeName(path).constData(),O_RDONLY|O_CLOEXEC|O_NONBLOCK);
    if (fd<0) return false;
    const auto closeFile=qScopeGuard([fd] { ::close(fd); });
    struct stat status{};
    if (::fstat(fd,&status)!=0 || !S_ISREG(status.st_mode)) return false;
    QFile file;
    if (!file.open(fd,QIODevice::ReadOnly)) return false;
#endif
    auto header=file.read(4096);
    QBuffer buffer(&header);
    buffer.open(QIODevice::ReadOnly);
    static const QSet<QByteArray> formats{"png","jpeg","webp","bmp","tiff","exr","hdr"};
    return formats.contains(QImageReader::imageFormat(&buffer).toLower());
}
QString inferKind(const QString& path) {
    if (path.endsWith(".selection.json",Qt::CaseInsensitive)) return "selection";
    if (path.endsWith(".ptex",Qt::CaseInsensitive) || path.endsWith(".materialgraph.json",Qt::CaseInsensitive)) return "graph";
    if (audioPath(path)) return "audio";
    if (videoPath(path)) return "video";
    if (imagePath(path) || rasterHeader(path)) return "image";
    return FilePreview::isTextPath(path)?"file":"model";
}
bool rasterComparisonInput(const QString& path,bool allowMissing) {
    return rasterHeader(path) || (allowMissing && !QFileInfo::exists(path) &&
        imagePath(path) && QFileInfo(path).suffix().compare("svg",Qt::CaseInsensitive)!=0);
}
QString beforeImageId(const QString& id) {
    return "before-"+QString::fromLatin1(preview::sha256(id.toUtf8()).toHex().left(32));
}
bool playbackKind(const QString& kind) { return kind=="video" || kind=="audio"; }
QJsonArray droppedFiles(const QMimeData* mime) {
    QJsonArray paths;
    for (const auto& url:mime->urls())
        if (url.isLocalFile() && !QFileInfo(url.toLocalFile()).isDir()) paths.append(url.toLocalFile());
    return paths;
}
bool acceptFileDrag(QDropEvent* event) {
    if (!(event->possibleActions() & Qt::CopyAction) || droppedFiles(event->mimeData()).isEmpty()) {
        event->ignore(); return false;
    }
    event->setDropAction(Qt::CopyAction); event->accept(); return true;
}
QString absolute(const QString& path) { return QDir::cleanPath(QFileInfo(path).absoluteFilePath()); }
QString preferenceGroup(const QString& kind) { return kind=="model" || kind=="material" ? "3d" : kind; }
QString comparisonGroup(const QJsonObject& config) {
    const auto kind=config["kind"].toString();
    return kind=="image"?"image":kind=="model" || kind=="material"?"3d":QString();
}
QString captureDirectory() { return screenshotDirectory(); }
QJsonObject inspectionConfig(const Entry& entry) {
    auto config=entry.config, view=entry.inspectionView, options=config.value("inspection").toObject();
    if (config.value("camera").isObject()) view["camera"]=config["camera"];
    view["orthographic"]=config["settings"].toObject()["orthographic"].toBool();
    options["view"]=view; config["inspection"]=options;
    return config;
}

class PreviewCheckBox final : public QCheckBox {
    const bool overlay;
public:
    PreviewCheckBox(QWidget* parent,bool overlay):QCheckBox(parent),overlay(overlay) {}
protected:
    bool hitButton(const QPoint& point) const override { return rect().contains(point); }
    void paintEvent(QPaintEvent*) override {
        QPainter painter(this); painter.setRenderHint(QPainter::Antialiasing);
        const QRectF box((width()-16)/2.0,(height()-16)/2.0,16,16);
        const auto pal=palette();
        Chrome::check(painter,box,isChecked(),underMouse() || hasFocus(),
                      overlay?Theme::overlayAccent:pal.highlight().color(),
                      overlay?Theme::overlayInk:pal.highlightedText().color(),
                      overlay?QColor("#c1c1c5"):pal.placeholderText().color(),
                      overlay?QColor("#242428"):pal.base().color());
    }
};

class PreviewCard final : public QFrame {
public:
    PreviewCard(QWidget* parent, const QString& title, const QString& path, const QString& kind,bool native)
        : QFrame(parent), fullTitle(title), fullPath(path), presentation(previewPresentation(kind)), video(kind=="video") {
        setFrameShape(QFrame::NoFrame); setMinimumSize(100,100);
        content=new QVBoxLayout(this); content->setContentsMargins(0,0,0,0); content->setSpacing(0);
        header=new QFrame(this); header->setObjectName("viewOverlay");
        // Small native overlays share the container's stacking context with the
        // embedded OpenGL window. A full-window overlay would intercept orbiting.
        setNativeOverlay(header,native);
        const auto style=Theme::overlay();
        header->setStyleSheet(style);
        auto* row=new QHBoxLayout(header); row->setContentsMargins(7,1,7,1); row->setSpacing(0);
        name=new QLabel(title,header); name->setTextFormat(Qt::PlainText); name->setToolTip(title+"\n"+path);
        name->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        name->setFont(Library::type(name->font(),13,QFont::DemiBold)); row->addWidget(name,1);
        controls=new QFrame(this); controls->setObjectName("viewOverlay"); setNativeOverlay(controls,native);
        const bool overlay=!presentation.integratedHeader;
        controls->setStyleSheet(overlay?style:Theme::actions()+R"(
            QToolButton { padding:0; }
            QToolButton#removePreview:hover { background:rgba(224,50,87,48); border-color:#dc4665; }
        )");
        auto* buttons=new QHBoxLayout(controls); buttons->setContentsMargins(overlay?3:0,1,overlay?3:0,1); buttons->setSpacing(overlay?1:2);
        fit=new QToolButton(controls); fit->setText("Fit"); fit->setToolTip("Fit camera / image (also double click)");
        reset=new QToolButton(controls); reset->setText("Reset"); reset->setToolTip("Reset camera angle, pan and zoom");
        fit->setAccessibleName("Fit preview"); fit->setIcon(Chrome::icon(Chrome::Symbol::Fit,true));
        reset->setIcon(Chrome::icon(Chrome::Symbol::Reset,true));
        reset->setAccessibleName("Reset camera"); reset->hide();
        options=new QToolButton(controls); options->setIcon(Chrome::icon(Chrome::Symbol::More,overlay)); options->setToolTip("Preview options");
        options->setAccessibleName("Preview options");
        remove=new QToolButton(controls); remove->setObjectName("removePreview"); remove->setIcon(Chrome::icon(Chrome::Symbol::Close,overlay)); remove->setToolTip("Remove this preview");
        remove->setAccessibleName("Close preview");
        for (auto* button:{fit,reset,options,remove}) { button->setCursor(Qt::PointingHandCursor); button->setFixedSize(32,28); button->setFocusPolicy(Qt::StrongFocus); buttons->addWidget(button); }
        selectBox=new PreviewCheckBox(controls,overlay); selectBox->setCursor(Qt::PointingHandCursor); selectBox->setFixedSize(28,28);
        selectBox->setObjectName("selectPreview"); selectBox->setAccessibleName("Select preview: "+title);
        selectBox->setToolTip("Select for Close selected · Ctrl+click to toggle · Shift+click for a range");
        buttons->addWidget(selectBox);
        footer=new LoadingLabel(this); footer->setTextFormat(Qt::PlainText); setNativeOverlay(footer,native);
        footer->setTextInteractionFlags(Qt::TextSelectableByMouse);
        footer->setStyleSheet("color:#d1d1d5;background:#1e1e21;border:none;border-radius:5px;padding:2px 6px;");
        footer->setFont(Library::type(font(),12,QFont::Medium));
        triangles=new QLabel(this); triangles->setTextFormat(Qt::PlainText); setNativeOverlay(triangles,native);
        triangles->setStyleSheet(footer->styleSheet()); triangles->setAccessibleName("Triangle count"); triangles->hide();
        if(kind=="model" || kind=="material") for(const auto& text:{"Perspective","Front","Right","Top"}) {
            auto* label=new QLabel(text,this); setNativeOverlay(label,native);
            label->setStyleSheet("QLabel {color:#edf2ff;background:#191f2b;border:1px solid #3b4559;border-radius:5px;padding:2px 6px;}");
            label->setAttribute(Qt::WA_TransparentForMouseEvents); label->hide(); fourLabels.append(label);
        }
        if(kind=="image") {
            shelf=new QFrame(this); shelf->setObjectName("imageShelf");
            shelf->setStyleSheet(Theme::overlay()+R"(
                QFrame#imageShelf { background:#1e1e21; border:none;
                    border-bottom-left-radius:10px; border-bottom-right-radius:10px; }
                QToolButton { background:transparent; color:#f5f5f5; font-weight:600; }
                QToolButton:hover { background:#37373b; }
                QToolButton:pressed { background:#47474b; }
                QFrame#imageMagnification { background:#29292d; border-radius:6px; }
            )");
            auto* zoom=new QFrame(shelf);
            zoom->setObjectName("imageMagnification");
            auto* bar=new QHBoxLayout(zoom);
            bar->setContentsMargins(2,1,2,1); bar->setSpacing(1);
            auto makeButton=[&](const QString& text,const QString& tip,int width) {
                auto* button=new QToolButton(zoom); button->setText(text);
                button->setToolTip(tip); button->setAccessibleName(tip);
                button->setFixedSize(width,28);
                button->setCursor(Qt::PointingHandCursor); button->setFocusPolicy(Qt::StrongFocus);
                button->setFont(Library::type(this->font(),width<40?17:12));
                bar->addWidget(button); return button;
            };
            zoomOut=makeButton("−","Zoom out",30);
            zoomReadout=makeButton("Fit","Zoom relative to fit · Click to reset",57);
            zoomIn=makeButton("+","Zoom in",30);
            zoom->setFixedSize(123,30);
            connect(zoomReadout,&QToolButton::clicked,fit,&QToolButton::click);
            for(auto* button:{zoomOut,zoomIn})connect(button,&QToolButton::clicked,this,[this,button] {
                if(auto* image=dynamic_cast<ImageView*>(surface))
                    image->zoomBy(button==zoomIn?1.25:.8,QPointF(image->width()/2.,image->height()/2.));
            });
            header->setStyleSheet("QFrame#viewOverlay {background:#1e1e21;border:none;border-radius:8px;} QLabel {color:#efeff1;}");
            controls->setStyleSheet(Theme::overlay()+R"(
                QFrame#viewOverlay { background:#1e1e21; border:none; }
                QToolButton { background:transparent; }
                QToolButton:hover { background:#3c3c40; }
                QToolButton:pressed { background:#4b4b50; }
            )");
        }
        if (playbackKind(kind)) {
            playback=new VideoControls(this,kind=="audio");
        }
        if (kind=="model") {
            animation=new AnimationControls(this);
            dockAnimation=native && QGuiApplication::platformName().startsWith("wayland");
            setNativeOverlay(animation,native && !dockAnimation);
            animation->hide();
        }
        idle.setSingleShot(true); idle.setInterval(700);
        connect(&idle,&QTimer::timeout,this,[this] {
            if (!videoReady || !isVisible() || QGuiApplication::mouseButtons()!=Qt::NoButton ||
                QApplication::activePopupWidget() || QApplication::activeModalWidget()) return;
            auto* focused=QApplication::focusWidget();
            if (keyboardControls && focused && playback->isAncestorOf(focused)) return;
            for (auto* overlay:{header,controls,static_cast<QFrame*>(playback)}) {
                const auto pointer=overlay->mapFromGlobal(QCursor::pos());
                if (overlay->isVisible() && (overlay->mask().isEmpty()?overlay->rect().contains(pointer):overlay->mask().contains(pointer))) return;
            }
            conceal();
        });
        if (video) connect(qApp,&QApplication::focusChanged,this,[this](QWidget* before,QWidget* after) {
            if ((before && playback->isAncestorOf(before)) || (after && playback->isAncestorOf(after))) activity();
        });
    }
    ~PreviewCard() override { disconnect(qApp,nullptr,this,nullptr); }
    ImageView* retargetImage(const QString& title,const QString& path,QImage placeholder) {
        auto* image=static_cast<ImageView*>(surface);
        image->resetSource(std::move(placeholder));
        fullTitle=title; fullPath=path; imageInfo.clear();
        name->setToolTip(title+"\n"+path);
        selectBox->setAccessibleName("Select preview: "+title);
        return image;
    }
    void setSurface(QWidget* widget,QWindow* native=nullptr) { surface=widget; nativeSurface=native; content->addWidget(widget); updateOverlays(); place(); }
    void activity(bool userInput=false) {
        if (!video || idleTransition || (awaitingFullscreenInput && !userInput)) return;
        if (userInput) awaitingFullscreenInput=false;
        idleHidden=false; unsetCursor();
        if (nativeSurface) nativeSurface->unsetCursor();
        updateOverlays();
        if (videoReady && isVisible()) idle.start();
        else idle.stop();
    }
    void inputActivity(QObject* object,QEvent* event) {
        if (!video) return;
        switch (event->type()) {
        case QEvent::MouseMove: {
            const auto position=static_cast<QMouseEvent*>(event)->globalPosition().toPoint();
            if (position==pointerPosition) break;
            pointerPosition=position;
            keyboardControls=false; activity(true); break;
        }
        case QEvent::MouseButtonPress: case QEvent::Wheel:
            keyboardControls=false; activity(true); break;
        case QEvent::MouseButtonRelease: case QEvent::Enter:
            activity(); break;
        case QEvent::Leave: activity(); break;
        case QEvent::FocusIn: {
            const auto reason=static_cast<QFocusEvent*>(event)->reason();
            if (reason==Qt::TabFocusReason || reason==Qt::BacktabFocusReason || reason==Qt::ShortcutFocusReason) {
                keyboardControls=true;
                activity(true);
            } else activity();
            break;
        }
        case QEvent::KeyPress:
            if (auto* widget=qobject_cast<QWidget*>(object); widget && playback->isAncestorOf(widget)) keyboardControls=true;
            activity(true); break;
        default: break;
        }
    }
    void setPlayback(const QJsonObject& settings,const QJsonObject& metrics,std::shared_ptr<const preview::AudioWaveform> waveform={}) {
        playback->setWaveform(std::move(waveform));
        playback->setPlayback(settings,metrics);
        if (!video) return;
        const bool ready=metrics["engine"].toBool(), nextPaused=settings["paused"].toBool();
        const bool changed=ready!=videoReady || nextPaused!=paused;
        videoReady=ready; paused=nextPaused;
        if (changed) activity();
    }
    void setImageInfo(bool solo,const QJsonObject& metrics) {
        if(!shelf)return;
        imageInfo.clear();
        if(solo && metrics["width"].toInt()) {
            const auto suffix=QFileInfo(fullPath).suffix().toUpper();
            imageInfo=(suffix.size()<=8 && !suffix.isEmpty()?suffix+"    ":QString())+
                QString("%1 × %2").arg(metrics["width"].toInt()).arg(metrics["height"].toInt());
        }
        refreshZoom(metrics["image_view"].toObject());
        place(false);
    }
    void refreshZoom(const QJsonObject& state) {
        if(!shelf)return;
        const double scale=state["zoom"].toDouble(1);
        const auto offset=state["pan"].toArray();
        const bool fit=qFuzzyCompare(scale,1.) && qFuzzyIsNull(offset[0].toDouble()) && qFuzzyIsNull(offset[1].toDouble());
        const auto next=fit?QString("Fit"):QString::number(scale,'f',2)+"×";
        if(zoomReadout->text()!=next)zoomReadout->setText(next);
        zoomOut->setEnabled(scale>.05); zoomIn->setEnabled(scale<32.);
    }
    void setSelected(bool selected) {
        const auto title=(selected?"Active preview: ":"Preview: ")+fullTitle;
        if (accessibleName()!=title) setAccessibleName(title);
    }
    void setAnimation(const QJsonObject& settings,const QJsonObject& metrics) {
        if (!animation) return;
        animation->setPlayback(settings,metrics);
        const bool available=!metrics["animations"].toArray().isEmpty();
        if (animationAvailable!=available) { animationAvailable=available; updateOverlays(); place(); }
    }
    void setPartPreviews(const QString& key,const QString& summary,const QJsonArray& pages,std::function<QImage(int)> fetch) {
        if(!partPreviews && summary.isEmpty()) return;
        if(!partPreviews) {
            partPreviews=new preview::PartPreviews(this);
            setNativeOverlay(partPreviews,header->testAttribute(Qt::WA_NativeWindow));
            partPreviews->hide();
        }
        partPreviews->setContent(key,summary,pages,std::move(fetch)); place();
    }
    void setFullscreen(bool value) {

        if (playback) playback->setFullscreen(value);
        if (inFullscreen==value) return;
        inFullscreen=value;
        if (shelf)place();
        if (!video) return;
        awaitingFullscreenInput=value;
        if (value) { pointerPosition=QCursor::pos(); conceal(); }
        else activity();
    }
    void setStatus(const QString& text,const QString& tooltip) {
        static_cast<LoadingLabel*>(footer)->setLoading(text.startsWith("Loading") || text.startsWith("Building"));
        statusText=text; footer->setToolTip(tooltip); updateStatus();
    }
    void updateStatus() { updateOverlays(); place(); }
    void updateTriangles(const QJsonObject& config,const QJsonObject& metrics) {
        const auto kind=config["kind"].toString();
        for(int i=0;i<fourLabels.size();++i) {
            fourLabels[i]->setVisible(metrics["engine"].toBool() && metrics["backend"]!="vtk-gltf" && config["settings"].toObject()["four_view"].toBool());
            if(i==0)fourLabels[i]->setText(config["settings"].toObject()["orthographic"].toBool()?"Orthographic":"Perspective");
        }
        const bool visible=(kind=="model" || kind=="material") && metrics["engine"].toBool() &&
            config["settings"].toObject()["triangles"].toBool(true);
        const auto count=metrics["triangles"];
        triangleText=count.isDouble()?QString("%1 tris").arg(compactTriangleCount(count.toInteger())):QString("Tris —");
        const auto topology=metrics["topology"].toObject();
        const auto quadCount=topology["quads"].toInteger();
        if(quadCount>0)triangleText=QString("%1 quads · %2").arg(compactTriangleCount(quadCount),triangleText);
        triangles->setToolTip(count.isDouble()?QString("%1 tris\nLoaded geometry · source triangles (including instances)").arg(QLocale().toString(count.toInteger())):
            "Triangle count is available for GLB, glTF, OBJ and material samples.");
        if(quadCount>0)triangles->setToolTip(QString("%1 source faces · %2 quads · %3 n-gons\n%4 triangles after tessellation")
            .arg(QLocale().toString(topology["faces"].toInteger()),QLocale().toString(quadCount),
                QLocale().toString(topology["ngons"].toInteger()),QLocale().toString(count.toInteger())));
        triangles->setVisible(visible); place();
    }
    QJsonObject overlays(QWidget* window) const {
        QJsonObject result;
        for (const auto& item: {std::pair{"name",static_cast<QWidget*>(header)}, {"controls",static_cast<QWidget*>(controls)},
                               {"selection",static_cast<QWidget*>(selectBox)},
                               {"close",static_cast<QWidget*>(remove)},
                               {"status",static_cast<QWidget*>(footer)}, {"triangles",static_cast<QWidget*>(triangles)},
                               {"playback",static_cast<QWidget*>(playback)},{"animation",static_cast<QWidget*>(animation)}}) {
            if (!item.second) continue;
            const auto p=item.second->mapTo(window,QPoint());
            bool nativeProjectPane=false;
            for(auto* parent=item.second->nativeParentWidget();parent;parent=parent->nativeParentWidget())
                if(parent->objectName()=="projectPane") { nativeProjectPane=true; break; }
            result[item.first]=QJsonObject{{"x",p.x()},{"y",p.y()},{"width",item.second->width()},{"height",item.second->height()},
                {"native_project_pane",nativeProjectPane},
                {"visible",item.second->isVisible()},{"loading",item.second->property("loading").toBool()}};
        }
        if(shelf) {
            for(const auto& item:{std::pair{"zoom_in",zoomIn},{"zoom_out",zoomOut},{"zoom_reset",zoomReadout}}) {
                const auto point=item.second->mapTo(window,QPoint());
                result[item.first]=QJsonObject{{"x",point.x()},{"y",point.y()},{"width",item.second->width()},
                    {"height",item.second->height()},{"visible",item.second->isVisible()},{"text",item.second->text()}};
            }
        }
        if(partPreviews) result["part_maps"]=partPreviews->describe(window);
        QJsonArray panes;
        for(auto* label:fourLabels)panes.append(QJsonObject{{"label",label->text()},{"visible",label->isVisible()}});
        result["axis_panes"]=panes;
        auto selection=result["selection"].toObject(); selection["checked"]=selectBox->isChecked(); result["selection"]=selection;
        return result;
    }
    void compose(QPainter& painter, QWidget* window) {
        for(auto* label:fourLabels)if(label->isVisible())painter.drawPixmap(label->mapTo(window,QPoint()),label->grab());
        if(presentation.integratedHeader) return;
        for (auto* widget: {static_cast<QWidget*>(shelf),static_cast<QWidget*>(header),static_cast<QWidget*>(controls),static_cast<QWidget*>(footer),
                           static_cast<QWidget*>(triangles),static_cast<QWidget*>(playback),static_cast<QWidget*>(animation),
                           static_cast<QWidget*>(partPreviews)})
            if (widget && widget->isVisible()) {
                const auto origin=widget->mapTo(window,QPoint());
                painter.save();
                if (!widget->mask().isEmpty()) painter.setClipRegion(widget->mask().translated(origin),Qt::IntersectClip);
                painter.drawPixmap(origin,widget->grab()); painter.restore();
            }
    }
    QToolButton *fit, *reset, *options, *remove;
    QWidget* actionBar() const { return controls; }
    QCheckBox* selectBox;
    VideoControls* playback=nullptr;
    AnimationControls* animation=nullptr;
    QLabel* footer;
protected:
    bool event(QEvent* event) override {
        const bool result=QFrame::event(event);
        if (event->type()==QEvent::LayoutRequest && surface) place(false);
        return result;
    }
    void resizeEvent(QResizeEvent* event) override { QFrame::resizeEvent(event); place(); }
    void showEvent(QShowEvent* event) override {
        QFrame::showEvent(event); QTimer::singleShot(0,this,[this] { place(); activity(); });
    }
    void hideEvent(QHideEvent* event) override { idle.stop(); QFrame::hideEvent(event); }
private:
    void conceal() {
        idle.stop(); idleTransition=true; idleHidden=true;
        auto* focused=QApplication::focusWidget();
        if (focused && playback->isAncestorOf(focused) && surface) surface->setFocus(Qt::OtherFocusReason);
        updateOverlays(); setCursor(Qt::BlankCursor);
        if (nativeSurface) nativeSurface->setCursor(Qt::BlankCursor);
        idleTransition=false;
    }
    void updateOverlays() {
        header->setVisible(!idleHidden && !presentation.integratedHeader); controls->setVisible(!idleHidden);
        if (playback) playback->setVisible(!idleHidden);
        if (animation) animation->setVisible(animationAvailable);
        const bool steady=statusText.startsWith("Live");
        footer->setVisible(presentation.integratedHeader?!steady:!idleHidden || !steady);
        if(presentation.integratedHeader) {
            footer->setText(statusText);
            controls->setToolTip(fullTitle+"\n"+fullPath+"\n"+footer->toolTip());
        }
    }
    void place(bool restack=true) {
        if(presentation.integratedHeader) {
            fit->hide(); reset->hide();
            return;
        }
        name->ensurePolished(); footer->ensurePolished(); triangles->ensurePolished(); controls->ensurePolished();
        const int inset=6;
        const bool dense=width()<300;
        fit->setVisible(!dense && presentation.fit); remove->setVisible(!dense);
        reset->setVisible(presentation.resetCamera && !dense);
        const int headerHeight=34;
        const bool dock=shelf && !inFullscreen && height()>=125;
        const int barHeight=dock?34:0;
        const bool centerZoom=dock && width()>=600;
        if(shelf) {
            shelf->setVisible(dock);
            if(dock) {
                shelf->setGeometry(0,height()-barHeight,width(),barHeight);
                auto* zoom=zoomReadout->parentWidget();
                zoom->setVisible(centerZoom);
                zoom->move((width()-zoom->width())/2,(barHeight-zoom->height())/2);
            }
        }
        const int rowTop=dock?height()-(barHeight+headerHeight)/2:inset;
        const int controlWidth=controls->sizeHint().width();
        controls->setGeometry(width()-inset-controlWidth,rowTop,controlWidth,headerHeight);
        controls->layout()->activate();
        const int available=std::max(1,centerZoom?width()/2-82:width()-2*inset-controlWidth-4);
        const bool live=statusText.startsWith("Live");
        const QString label=dock && !imageInfo.isEmpty()?imageInfo:fullTitle;
        const bool inlineStatus=(dock || live) && available>145;
        const int reserved=inlineStatus?(live?57:available/2):0;
        const int nameWidth=std::max(1,std::min(available-reserved,name->fontMetrics().horizontalAdvance(label)+18));
        header->setGeometry(inset,rowTop,nameWidth,headerHeight);
        header->layout()->activate();
        name->setText(name->fontMetrics().elidedText(label,Qt::ElideRight,std::max(0,nameWidth-16)));
        const int badgeWidth=std::max(1,width()-2*inset);
        const QString badge=live?QStringLiteral("Live"):statusText;
        const int badgeRoom=inlineStatus?available-nameWidth-3:badgeWidth;
        footer->setText(footer->fontMetrics().elidedText(badge,Qt::ElideRight,std::max(0,badgeRoom-13)));
        if(footer->property("steady").toBool()!=live) {
            footer->setProperty("steady",live);
            footer->setStyleSheet(live?"color:#89dfb2;background:#1e1e21;border:none;border-radius:6px;padding:2px 6px;":
                                         "color:#f8d6b4;background:#1e1e21;border:none;border-radius:6px;padding:2px 6px;");
        }
        if(inlineStatus)footer->setGeometry(inset+nameWidth+3,rowTop+5,std::min(badgeRoom,footer->sizeHint().width()),24);
        else if(dock && live)footer->setGeometry(inset,rowTop,0,0);
        else footer->setGeometry(inset,dock?rowTop-27:inset+headerHeight+4,std::min(badgeWidth,footer->sizeHint().width()),24);
        triangles->setText(triangles->fontMetrics().elidedText(triangleText,Qt::ElideRight,std::max(0,badgeWidth-12)));
        int triangleTop=std::max(inset,height()-inset-24);
        for(int i=0;i<fourLabels.size();++i) {
            auto* label=fourLabels[i]; label->adjustSize();
            const QPoint origin=surface?surface->pos():QPoint();
            const QSize extent=surface?surface->size():size();
            label->move(origin+QPoint((i%2)*extent.width()/2+inset,(i/2)*extent.height()/2+(i<2?70:inset)));
        }
        if (playback) {
            playback->setCondensed(height()<145);
            const int barHeight=playback->sizeHint().height();
            playback->setGeometry(inset,std::max(inset,height()-inset-barHeight),badgeWidth,barHeight);
            playback->layout()->activate();
        }
        int transportHeight=barHeight;
        if (animation && animationAvailable) {
            animation->setCondensed(height()<145);
            const int barHeight=animation->sizeHint().height();
            animation->setGeometry(inset,std::max(inset,height()-inset-barHeight),badgeWidth,barHeight);

            animation->layout()->activate();
            triangleTop=std::max(inset,animation->y()-28);
            if (dockAnimation) transportHeight=barHeight+2*inset;
        }
        // Keep the Wayland OpenGL subsurface above the raster transport.
        if(content->contentsMargins().bottom()!=transportHeight) content->setContentsMargins(0,0,0,transportHeight);
        // This is a native window. Moving it to the static-model position and
        // then above the transport flashes both locations on playback reflow.
        triangles->setGeometry(inset,triangleTop,std::min(badgeWidth,triangles->sizeHint().width()),24);
        // Readout changes request layout while playing. Existing overlays keep
        // their stacking order; cycling native siblings to the top adds churn.
        if(partPreviews) {
            const int top=inset+headerHeight+4+(footer->isHidden()?0:footer->height()+4);
            partPreviews->placeAt(width()-inset,triangleTop-4,badgeWidth,triangleTop-4-top);
        }
        if(restack) {
            if(partPreviews && partPreviews->isVisible()) partPreviews->raise();
            for(auto* label:fourLabels)label->raise();
            header->raise(); controls->raise(); footer->raise(); triangles->raise();
            if(playback)playback->raise();
            if(animation && animationAvailable)animation->raise();
        }
    }
    QString fullTitle, fullPath, statusText, triangleText;
    PreviewPresentation presentation;
    QFrame *header, *controls, *shelf=nullptr;
    QToolButton *zoomOut=nullptr,*zoomIn=nullptr,*zoomReadout=nullptr;
    QString imageInfo;
    preview::PartPreviews* partPreviews=nullptr;
    QLabel *name, *triangles;
    QList<QLabel*> fourLabels;
    QVBoxLayout* content;
    bool video=false, videoReady=false, paused=false, idleHidden=false, keyboardControls=false;
    bool idleTransition=false;
    bool inFullscreen=false, awaitingFullscreenInput=false;
    bool animationAvailable=false, dockAnimation=false;
    QPoint pointerPosition=QCursor::pos();
    QTimer idle;
    QWindow* nativeSurface=nullptr;
    QWidget* surface=nullptr;
};
}

void PreviewWindow::refreshPartPreviews(const QString& id,const QJsonObject& state) {
    const auto entry=service->entries.value(id);
    if(!entry || !entry->card || !entry->view) return;
    const QString key=state["revision"].toString()+state["dependency_revision"].toString()+state["selected"].toString();
    const auto details=state["part_details"].toObject();
    const auto summary=details.isEmpty()?QString():QString("%1 tris · %2 maps")
        .arg(QLocale().toString(details["triangles"].toInteger())).arg(details["map_count"].toInt());
    static_cast<PreviewCard*>(entry->card)->setPartPreviews(key,summary,details["images"].toArray(),[this,id](int index) {
        const auto current=service->entries.value(id);
        return current && current->view?current->view->inspectionImage(index):QImage{};
    });
}

Service::Service(QString sock, QString state, QString runtime)
    : socketPath(std::move(sock)), statePath(std::move(state)),
      runtimePath(runtime.isEmpty()?(preview::isNamedPipePath(socketPath)?statePath:QFileInfo(socketPath).absolutePath()):std::move(runtime)) {
    cache.setDiagnosticsDirectory(statePath);
    projectPreloadDelay.setSingleShot(true); projectPreloadDelay.setInterval(250);
    connect(&projectPreloadDelay,&QTimer::timeout,this,[this] { preloadReturnTarget(true); });
    qApp->installEventFilter(this);
    debounce.setSingleShot(true); debounce.setInterval(220);
    connect(&debounce, &QTimer::timeout, this, &Service::changed);
    connect(&watcher, &QFileSystemWatcher::fileChanged, this, [this] { debounce.start(); });
    connect(&watcher, &QFileSystemWatcher::directoryChanged, this, [this] { debounce.start(); });
    server.setSocketOptions(QLocalServer::UserAccessOption);
    connect(&server, &QLocalServer::newConnection, this, [this] {
        while (server.hasPendingConnections()) {
            auto* socket = server.nextPendingConnection();
            if (++clients > 64) { --clients; socket->abort(); socket->deleteLater(); continue; }
            socket->setReadBufferSize(MaxMessage+1);
            connect(socket, &QLocalSocket::disconnected, this, [this, socket] { --clients; socket->deleteLater(); });
            QTimer::singleShot(5000, socket, [socket] { socket->abort(); socket->deleteLater(); });
            connect(socket, &QLocalSocket::readyRead, this, [this, socket] {
                if (socket->property("answered").toBool()) return;
                if (socket->bytesAvailable() > MaxMessage) { socket->abort(); return; }
                if (!socket->canReadLine()) return;
                socket->setProperty("answered", true);
                QJsonParseError error;
                auto doc = QJsonDocument::fromJson(socket->readLine(MaxMessage + 1), &error);
                auto message=doc.object();
                // Keep the live messaging capability out of the registry, notifications and diagnostics.
                const auto channel=message.take("agy_channel").toObject();
                activeSocket = socket;
                auto response = error.error == QJsonParseError::NoError && doc.isObject()
                    ? request(message,incomingAgentRequest(socket,message)) : failure("Invalid JSON object");
                activeSocket = nullptr;
                const auto method=message["method"].toString();
                if (response["ok"].toBool() && !channel.isEmpty() && (method=="add" || method=="show" || method=="open")) {
                    const auto source=method=="add"?message["entry"].toObject():message;
                    agyChannels.remember(source["agy"].toObject()["conversation_id"].toString(),channel);
                }
                socket->write(QJsonDocument(response).toJson(QJsonDocument::Compact) + '\n');
#ifdef _WIN32
                // On Windows Named Pipes, disconnectFromServer() invokes DisconnectNamedPipe()
                // as soon as bytes enter the pipe buffer, which can discard unread data and
                // cause ERROR_PIPE_NOT_CONNECTED on the client. Flush and let the client close
                // its handle after reading the newline-terminated reply; the 5s timer bounds
                // unresponsive peers.
                socket->flush();
#else
                socket->disconnectFromServer();
#endif
            });
        }
    });
}
Service::~Service() { for (auto& e : entries) stopBuilder(*e); window.reset(); }
void Service::openDesktopFiles(const QStringList& files) {
    const auto response=request(preview::desktopRequest(files));
    if (!response.value("ok").toBool()) {
        if (!window) request({{"method","show"}});
        if (window) window->reportError(response.value("error").toString());
    }
}
bool Service::eventFilter(QObject* watched, QEvent* event) {
    if (watched==qApp && event->type()==QEvent::FileOpen) {
        const auto url=static_cast<QFileOpenEvent*>(event)->url();
        if (!url.isLocalFile() || url.toLocalFile().isEmpty()) return false;
        QTimer::singleShot(0,this,[this,path=url.toLocalFile()] { openDesktopFiles({path}); });
        return true;
    }
    if(event->type()==QEvent::Polish)
        if(auto* menu=qobject_cast<QMenu*>(watched))Popup::prepareMenu(menu);
    // Qt refreshes its separate tooltip palette on desktop theme changes.
    // Sync just before showing a tooltip, preserving a forced app appearance.
    if (event->type()==QEvent::ToolTip && theme!="auto") QToolTip::setPalette(QApplication::palette());
    return QObject::eventFilter(watched,event);
}
static preview::LibrarySource librarySource(const QString& id,const QJsonObject& config) {
    return {id,config.value(QLatin1StringView("label")).toString(),config.value(QLatin1StringView("project")).toString(),
            config.value(QLatin1StringView("path")).toString(),config.value(QLatin1StringView("kind")).toString()};
}

void Service::publishSources(QList<preview::LibrarySource> next) {
    if (sources==next) return;
    sources=std::move(next);
    membersByProject.clear();
    registeredPaths.clear();
    completeWatches=false;
    for (const auto& file:std::as_const(sources)) {
        membersByProject[file.project].append(file.id);
        registeredPaths.insert(file.path);
    }
}

bool Service::start(QString& error) {
    QElapsedTimer clock; clock.start();
    bool prunedProjects=false;
    thumbnailDirectory=preview::prepareThumbnailJobs(runtimePath);
    QFile state(statePath + "/previews.json");
    if (state.exists()) {
        if (!state.open(QIODevice::ReadOnly) || state.size() > preview::MaxRegistryBytes) { error="Cannot read preview state"; return false; }
        QJsonParseError parse;
        auto doc=QJsonDocument::fromJson(state.readAll(), &parse);
        const auto stateObj=doc.object();
        if (parse.error != QJsonParseError::NoError || !doc.isObject() || stateObj.value(QLatin1StringView("version")).toInt() != 1 || !stateObj.value(QLatin1StringView("entries")).isArray()) {
            error="Invalid preview state; preserved at " + state.fileName(); return false;
        }
        if (stateObj.contains(QLatin1StringView("theme"))) {
            const QJsonValue saved=stateObj.value(QLatin1StringView("theme"));
            if (!saved.isString() || !Theme::valid(saved.toString())) { error="Invalid saved theme"; return false; }
            theme=saved.toString();
        }
        if (stateObj.contains(QLatin1StringView("preferences")) && !stateObj.value(QLatin1StringView("preferences")).isObject()) { error="Invalid saved preferences"; return false; }
        if (stateObj.contains(QLatin1StringView("close_behavior"))) {
            const QJsonValue saved=stateObj.value(QLatin1StringView("close_behavior"));
            if (!saved.isString() || (saved!="left" && saved!="last")) { error="Invalid saved close behavior"; return false; }
            closeBehavior=saved.toString();
        }
        preferences=stateObj.value(QLatin1StringView("preferences")).toObject();
        static const QSet<QString> validPreferenceGroups{QStringLiteral("3d"),QStringLiteral("image"),QStringLiteral("video"),QStringLiteral("audio"),QStringLiteral("file")};
        for (auto i=preferences.begin();i!=preferences.end();++i) {
            if (!validPreferenceGroups.contains(i.key()) || !i.value().isObject()) { error="Invalid saved preference group"; return false; }
            QJsonObject config{{QStringLiteral("path"),statePath+"/preference-validation"},{QStringLiteral("kind"),i.key()=="3d"?QStringLiteral("model"):i.key()},{QStringLiteral("settings"),i.value()}};
            const auto invalid=validate(config,true);
            if (!invalid.isEmpty()) { error="Invalid saved preferences: "+invalid; return false; }
        }
        const auto savedEntries=stateObj.value(QLatin1StringView("entries")).toArray();
        QSet<QString> savedIds;
        savedIds.reserve(savedEntries.size());
        order.reserve(savedEntries.size());
        for (const auto& row:savedEntries) savedIds.insert(row[QLatin1StringView("id")].toString());
        auto pairSlots=MaxPreviewRegistrations-savedEntries.size();
        for (const auto& row:savedEntries) {
            auto config=row.toObject();
            // Older shortcut lookups inserted a null partner into unpaired registrations.
            if (config.value(QLatin1StringView("toggle_with")).isNull()) config.remove(QLatin1StringView("toggle_with"));
            const bool recoverPair=pairSlots>0 && config.value(QLatin1StringView("kind")).toString()==QLatin1StringView("file") && config.contains(QLatin1StringView("before")) &&
                !savedIds.contains(beforeImageId(config.value(QLatin1StringView("id")).toString()));
            auto result=add(config,true,true,{},false,recoverPair);
            if (!result.value(QLatin1StringView("ok")).toBool()) { error="Invalid saved preview: " + result.value(QLatin1StringView("error")).toString(); return false; }
            if (result.contains(QLatin1StringView("before_id"))) --pairSlots;
        }
        layout=stateObj.value(QLatin1StringView("layout")).toString(QStringLiteral("overview"));
        if (layout != "single" && layout != "grid" && layout != "overview" && layout != "projects" && layout != "gallery") { error="Invalid saved layout"; return false; }
        gridSize=stateObj.value(QLatin1StringView("grid_size")).toInt(2);
        if (gridSize<2 || gridSize>4 || (stateObj.contains(QLatin1StringView("grid_size")) && stateObj.value(QLatin1StringView("grid_size")).toDouble()!=gridSize)) { error="Invalid saved grid size"; return false; }
        const auto& state=stateObj;
        const auto savedProjectsValue=state.value(QLatin1StringView("projects"));
        if (!savedProjectsValue.isUndefined() && !savedProjectsValue.isArray()) { error="Invalid saved projects"; return false; }
        const auto savedProjects=savedProjectsValue.toArray();
        if (savedProjects.size()>MaxProjects) { error=projectLimitMessage(); return false; }
        projectOrder.reserve(savedProjects.size());
        const auto kIdV=QLatin1StringView("id"), kLabelV=QLatin1StringView("label"), kCurrentV=QLatin1StringView("current"), kParentV=QLatin1StringView("parent"), kProjectV=QLatin1StringView("project");
        const auto kLabelKey=QStringLiteral("label"), kCurrentKey=QStringLiteral("current"), kParentKey=QStringLiteral("parent");
        for (const auto& value:savedProjects) {
            const auto project=value.toObject(); const auto id=project.value(kIdV).toString();
            const auto labelVal=project.value(kLabelV); const auto label=labelVal.toString();
            const auto currentVal=project.value(kCurrentV);
            if (!isValidRegistryId(id) || projects.contains(id) || !labelVal.isString() ||
                label.trimmed().isEmpty() || label.size()>256 || !currentVal.isString()) { error="Invalid saved project"; return false; }
            const auto current=currentVal.toString();
            if (!current.isEmpty()) {
                const auto entryIt=entries.constFind(current);
                if (entryIt==entries.cend() || (*entryIt)->config.value(kProjectV).toString()!=id) { error="Invalid saved project current preview"; return false; }
            }
            QJsonObject metadata{{kLabelKey,labelVal},{kCurrentKey,current}};
            if (const auto parentVal=project.value(kParentV); !parentVal.isUndefined())
                metadata.insert(kParentKey,parentVal);
            projects.insert(id,std::move(metadata));
            projectOrder.append(id);
        }
        // Legacy raw clients may have project membership without a registry.
        for (const auto& id:order) {
            const auto entryIt=entries.constFind(id);
            if (entryIt==entries.cend()) continue;
            const auto project=(*entryIt)->config.value(kProjectV).toString();
            if (!project.isEmpty() && !projects.contains(project)) {
                if (projects.size()>=MaxProjects) { error=projectLimitMessage(); return false; }
                projects.insert(project,QJsonObject{{kLabelKey,project},{kCurrentKey,id}});
                projectOrder.append(project);
            }
        }
        if (const auto invalid=validateProjectParentsBulk(projects,projectOrder); !invalid.isEmpty()) {
            error="Invalid saved project parent: "+invalid; return false;
        }
        if ((state.contains(QLatin1StringView("group_projects")) && !state.value(QLatin1StringView("group_projects")).isBool()) ||
            (state.contains(QLatin1StringView("project_filter")) && !state.value(QLatin1StringView("project_filter")).isString())) { error="Invalid saved project filters"; return false; }
        groupByProject=state.value(QLatin1StringView("group_projects")).toBool(true); projectFilterId=state.value(QLatin1StringView("project_filter")).toString();
        if (state.contains(QLatin1StringView("overview_unviewed_only")) && !state.value(QLatin1StringView("overview_unviewed_only")).isBool()) { error="Invalid saved unviewed filter"; return false; }
        if (state.contains(QLatin1StringView("overview_incoming_only")) && !state.value(QLatin1StringView("overview_incoming_only")).isBool()) { error="Invalid saved incoming filter"; return false; }
        overviewUnviewedOnly=state.value(QLatin1StringView("overview_unviewed_only")).toBool();
        overviewIncomingOnly=state.value(QLatin1StringView("overview_incoming_only")).toBool();
        if (overviewUnviewedOnly && overviewIncomingOnly) { error="Invalid saved overview filters"; return false; }
        if (!projectFilterId.isEmpty() && projectFilterId!=QLatin1StringView("@ungrouped") && !projects.contains(projectFilterId)) { error="Unknown saved project filter"; return false; }
        projectGridSize=state.value(QLatin1StringView("project_grid_size")).toInt(0);
        if ((state.contains(QLatin1StringView("project_grid_size")) && (!state.value(QLatin1StringView("project_grid_size")).isDouble() || state.value(QLatin1StringView("project_grid_size")).toDouble()!=projectGridSize)) ||
            (projectGridSize!=0 && (projectGridSize<2 || projectGridSize>4))) { error="Invalid saved project grid size"; return false; }
        selected=state.value(QLatin1StringView("selected")).toString(order.value(0));
        newestUngrouped=projectCurrent({});
        ungroupedCurrent=state.value(QLatin1StringView("ungrouped_current")).toString(newestUngrouped);
        if (!ungroupedCurrent.isEmpty()) {
            const auto it=entries.constFind(ungroupedCurrent);
            if (it==entries.cend() || !(*it)->config.value(kProjectV).toString().isEmpty())
                ungroupedCurrent=newestUngrouped;
        } else {
            ungroupedCurrent=newestUngrouped;
        }
        if (state.contains(QLatin1StringView("comparison"))) {
            const auto savedComparison=state.value(QLatin1StringView("comparison"));
            if (!savedComparison.isArray()) { error="Invalid saved comparison"; return false; }
            for (const auto& id:savedComparison.toArray()) {
                const auto idStr=id.toString();
                const auto entry=entries.value(idStr);
                if (!id.isString() || !entry || comparisonGroup(entry->config).isEmpty() || comparison.contains(idStr) ||
                    (!comparison.isEmpty() && comparisonGroup(entry->config)!=comparisonGroup(entries[comparison.first()]->config))) { error="Invalid saved comparison preview"; return false; }
                comparison.append(idStr);
            }
            if (!comparison.isEmpty() && comparison.size()!=2) { error="Comparison requires two previews"; return false; }
        }
        if (state.contains(QLatin1StringView("camera_sync")) && !state.value(QLatin1StringView("camera_sync")).isBool()) { error="Invalid saved camera sync"; return false; }
        cameraSync=state.value(QLatin1StringView("camera_sync")).toBool(true);
        // Older registries retained empty groups forever. Waiting groups now
        // belong to the creating session, so restore only populated projects.
        QSet<QString> populated;
        populated.reserve(projects.size());
        for (const auto& id : order) {
            const auto entryIt=entries.constFind(id);
            if (entryIt==entries.cend()) continue;
            const auto project=(*entryIt)->config.value(kProjectV).toString();
            if (!project.isEmpty() && !populated.contains(project)) {
                populated.insert(project);
                const auto parent=projects.value(project)[kParentV].toString();
                if (!parent.isEmpty()) populated.insert(parent);
            }
        }
        if (populated.size()<projectOrder.size()) {
            QStringList kept;
            kept.reserve(populated.size());
            for (const auto& id : projectOrder) {
                if (populated.contains(id)) {
                    kept.append(id);
                } else {
                    projects.remove(id);
                    prunedProjects=true;
                    if (projectFilterId==id) projectFilterId.clear();
                }
            }
            projectOrder=std::move(kept);
        }
    }
    if (!selected.isEmpty() && !entries.contains(selected)) selected=order.value(0);
    if(prunedProjects) {
        try { save(); }
        catch(const std::exception& e) { error=QString("Cannot prune old projects: ")+e.what(); return false; }
    }
    if (entries.contains(selected) && entries[selected]->config.value("inspection").toObject()["enabled"].toBool()) inspectionId=selected;
    runtimeTiming["restore_ms"]=clock.nsecsElapsed()/1e6;
    loadIncoming();
    QList<preview::LibrarySource> restored;
    restored.reserve(order.size());
    for (const auto& id:std::as_const(order)) restored.append(librarySource(id,entries.value(id)->config));
    publishSources(std::move(restored));
    Theme::apply(theme);
    QLocalServer::removeServer(socketPath);
    if (!server.listen(socketPath)) { error=server.errorString(); return false; }
    runtimeTiming["service_start_ms"]=clock.nsecsElapsed()/1e6;
    return true;
}
void Service::save() {
    QElapsedTimer clock; clock.start();
    const auto kCurrentV=QLatin1StringView("current");
    const auto kParentV=QLatin1StringView("parent");
    const auto kCurrentKey=QStringLiteral("current");
    const auto kIdKey=QStringLiteral("id");

    struct ProjectSaveRow {
        QString id;
        QJsonObject metadata;
        QString savedCurrent;
        QString parent;
        QString lastMember;
        bool currentValid=false;
    };

    const qsizetype projectCount=projectOrder.size();
    QList<ProjectSaveRow> projectRows;
    projectRows.reserve(projectCount);
    QHash<QString,qsizetype> indexByProject;
    indexByProject.reserve(projectCount);
    for (const auto& id : projectOrder) {
        auto metadata=projects.value(id).toObject();
        auto savedCurrent=metadata.value(kCurrentV).toString();
        auto parent=metadata.value(kParentV).toString();
        indexByProject.insert(id,projectRows.size());
        projectRows.append({id,std::move(metadata),std::move(savedCurrent),std::move(parent),{},false});
    }

    QList<QJsonObject> rows;
    rows.reserve(order.size());
    QBitArray reusable(order.size());
    int reused=0;
    QList<preview::LibrarySource> nextSources;
    nextSources.reserve(order.size());
    QString ungroupedLast;
    bool ungroupedValid=false;
    QString lastProject;
    ProjectSaveRow* lastRow=nullptr;
    for (const auto& id : order) {
        const auto entryIt=entries.constFind(id);
        if (entryIt==entries.cend()) continue;
        const auto& config=(*entryIt)->config;
        const auto at=rows.size();
        if (at<savedEntries.size() && at<sources.size() && savedEntries.at(at)==config && sources.at(at).id==id) {
            nextSources.append(sources.at(at));
            reusable.setBit(at);
            ++reused;
        } else
            nextSources.append(librarySource(id,config));
        rows.append(config);
        const auto& project=nextSources.constLast().project;
        if (project.isEmpty()) {
            ungroupedLast=id;
            if (!ungroupedValid && id==ungroupedCurrent) ungroupedValid=true;
        } else {
            ProjectSaveRow* row=nullptr;
            if (lastRow && project==lastProject) {
                row=lastRow;
            } else if (const auto idxIt=indexByProject.constFind(project); idxIt!=indexByProject.cend()) {
                row=&projectRows[*idxIt];
                lastProject=project;
                lastRow=row;
            }
            if (row) {
                row->lastMember=id;
                if (!row->currentValid && id==row->savedCurrent) row->currentValid=true;
            }
        }
    }

    QSet<QString> parentsWithMembers;
    QSet<QString> parentsWithLiveChildren;
    for (const auto& row : projectRows) {
        if (row.parent.isEmpty()) continue;
        if (!row.lastMember.isEmpty()) {
            parentsWithMembers.insert(row.parent);
            parentsWithLiveChildren.insert(row.parent);
        } else if (row.savedCurrent.isEmpty()) {
            // Retain the parent in RAM while a session-only waiting child still references it.
            parentsWithLiveChildren.insert(row.parent);
        }
    }

    QJsonArray projectState;
    QJsonObject nextProjects;
    QStringList nextProjectOrder;
    nextProjectOrder.reserve(projectCount);
    QSet<QString> persistedProjects;
    persistedProjects.reserve(projectCount);
    for (auto& row : projectRows) {
        const QString& current=row.currentValid?row.savedCurrent:row.lastMember;
        // Membership comes from order, since bulk close persists before tearing
        // down live entries. Keep never-populated waiting groups only in RAM.
        if (current.isEmpty() && !row.savedCurrent.isEmpty() && !parentsWithLiveChildren.contains(row.id)) continue;
        row.metadata.insert(kCurrentKey,current);
        nextProjects.insert(row.id,row.metadata);
        nextProjectOrder.append(row.id);
        if (current.isEmpty() && !parentsWithMembers.contains(row.id)) continue;
        persistedProjects.insert(row.id);
        auto persisted=row.metadata;
        persisted.insert(kIdKey,row.id);
        projectState.append(std::move(persisted));
    }
    auto nextFilter=projectFilterId;
    if(!nextFilter.isEmpty() && nextFilter!=QLatin1StringView("@ungrouped") && !nextProjects.contains(nextFilter))nextFilter.clear();
    auto savedFilter=nextFilter;
    if(!savedFilter.isEmpty() && savedFilter!=QLatin1StringView("@ungrouped") && !persistedProjects.contains(savedFilter))savedFilter.clear();
    QSaveFile file(statePath + "/previews.json");
    if (!file.open(QIODevice::WriteOnly)) throw std::runtime_error(file.errorString().toStdString());
    file.setPermissions(QFileDevice::ReadOwner|QFileDevice::WriteOwner);
    // Ungrouped has no project record. Keep its current pane through background sends and later unrelated saves.
    const auto& latest=ungroupedLast;
    auto ungrouped=ungroupedCurrent;
    if((!backgroundPublication && latest!=newestUngrouped) || !ungroupedValid)ungrouped=latest;
    const QJsonDocument document(QJsonObject{{QStringLiteral("version"),1},{QStringLiteral("ungrouped_current"),ungrouped},{QStringLiteral("selected"),selected},{QStringLiteral("layout"),layout},{QStringLiteral("grid_size"),gridSize},{QStringLiteral("preferences"),preferences},
        {QStringLiteral("comparison"),QJsonArray::fromStringList(comparison)},{QStringLiteral("camera_sync"),cameraSync},{QStringLiteral("theme"),theme},{QStringLiteral("close_behavior"),closeBehavior},
        {QStringLiteral("projects"),std::move(projectState)},{QStringLiteral("project_grid_size"),projectGridSize},{QStringLiteral("group_projects"),groupByProject},{QStringLiteral("project_filter"),savedFilter},
        {QStringLiteral("overview_unviewed_only"),overviewUnviewedOnly},{QStringLiteral("overview_incoming_only"),overviewIncomingOnly}});
    // Layout changes still commit a complete registry. Only reuse bytes for
    // exactly equal entries in exactly the same order, including viewed flags.
    const bool unchanged=!encodedEntries.isEmpty() && reused==rows.size() && savedEntries.size()==rows.size();
    QByteArray payload;
    QList<int> ends;
    if (unchanged) payload=encodedEntries;
    else {
        // The first visit often changes one viewed flag in a library of
        // thousands. Copy complete matching rows without parsing JSON text.
        payload.reserve(encodedEntries.size());
        ends.reserve(rows.size());
        payload.append('[');
        for (int i=0;i<rows.size();++i) {
            if (i) payload.append(',');
            if (reusable.testBit(i)) {
                const int start=i?encodedEnds.at(i-1)+1:1;
                payload.append(encodedEntries.constData()+start,encodedEnds.at(i)-start);
            } else {
                payload.append(QJsonDocument(rows.at(i)).toJson(QJsonDocument::Compact));
            }
            ends.append(int(payload.size()));
        }
        payload.append(']');
    }
    auto header=document.toJson(QJsonDocument::Compact);
    header.chop(1);
    header.append(",\"entries\":");
    if (header.size()+payload.size()+1>preview::MaxRegistryBytes)
        throw std::runtime_error("Preview registry exceeds its saved size limit");
    const auto encodeMs=clock.nsecsElapsed()/1e6;
    if (file.write(header)!=header.size() || file.write(payload)!=payload.size() || !file.putChar('}') || !file.commit())
        throw std::runtime_error("Cannot save preview registry");
    if (!unchanged) {
        if (payload.size()<=2*1024*1024) {
            savedEntries=std::move(rows);
            encodedEntries=std::move(payload);
            encodedEnds=std::move(ends);
        } else {
            savedEntries={};
            encodedEntries={};
            encodedEnds={};
        }
    }
    runtimeTiming["save"]=QJsonObject{{"encode_ms",encodeMs},{"total_ms",clock.nsecsElapsed()/1e6},
                                      {"reused_entries",unchanged},{"reused_rows",reused}};
    // Publish UI indexes and fallback pointers only after the atomic write succeeds.
    publishSources(std::move(nextSources));
    projects=std::move(nextProjects); projectOrder=std::move(nextProjectOrder); projectFilterId=std::move(nextFilter);
    newestUngrouped=latest; ungroupedCurrent=std::move(ungrouped);
}
QString Service::validate(QJsonObject& c, bool restore) {
    if (QJsonDocument(c).toJson(QJsonDocument::Compact).size()>8192) return "Preview configuration exceeds 8 KiB";
    if (restore && c.contains("viewed") && !c["viewed"].isBool()) return "Invalid saved viewed status";
    if (const auto error=validateAgentOrigin(c); !error.isEmpty()) return error;
    if (c.contains("agy_channel")) return "agy_channel belongs on the request, outside the saved entry";
    if (const auto projectVal=c.value(QLatin1StringView("project")); !projectVal.isUndefined()) {
        const auto project=projectVal.toString();
        if (!projectVal.isString() || (!project.isEmpty() && !isValidRegistryId(project)))
            return "Project ID must use 1..64 letters, digits, underscores or hyphens";
    }
    QString path=c["path"].toString();
    if (path.isEmpty() || !QFileInfo(path).isAbsolute()) return "An absolute output file path is required";
    if (!restore && QFileInfo(path).isDir()) return "Output must be a file";
    c["path"]=absolute(path);
    QString kind=c["kind"].toString("auto");
    if (kind=="auto") kind=c.contains("before")?QStringLiteral("file"):inferKind(path);
    if (!restore && !preview::supportsKind(kind))
        return "This file needs the full desktop build with media and 3D support";
    if (kind != "image" && kind != "model" && kind != "material" && kind != "video" && kind != "audio" && kind != "graph" && kind != "file" && kind != "selection") return "Kind must be image, model, material, video, audio, graph, file or selection";
    if (c.contains("decisions")) {
        const auto target=c["decisions"].toString();
        if(kind!="selection" || !c["decisions"].isString() || target.size()>4096 || !QFileInfo(target).isAbsolute() ||
            preview::inspection::pathIdentity(target)==preview::inspection::pathIdentity(path)) return "Decisions require a selection and a separate absolute output path";
        c["decisions"]=absolute(target);
    }
    if(c.contains("before")) {
        const auto before=c["before"].toString();
        if(kind!="file" || !c["before"].isString() || before.isEmpty() || before.size()>4096 || !QFileInfo(before).isAbsolute() || (!restore && QFileInfo(before).isDir())) return "Before requires a file preview and an absolute file path";
        c["before"]=absolute(before);
    }
    if (!restore && !playbackKind(kind) && QFileInfo(path).size() > 256*1024*1024) return "Preview file exceeds 256 MiB";
    c["kind"]=kind;
    if (c.contains("inspection")) {
        if (kind!="model" || !c["inspection"].isObject()) return "inspection requires a model configuration";
        const auto options=c["inspection"].toObject();
        for (auto it=options.begin();it!=options.end();++it) {
            if (it.key()=="enabled") { if (!it.value().isBool()) return "inspection.enabled must be boolean"; }
            else if (it.key()=="review") {
                if (!it.value().isString() || !QFileInfo(it.value().toString()).isAbsolute() || it.value().toString().toUtf8().size()>4096 || it.value()==c["path"])
                    return "inspection.review requires a separate absolute file path";
            } else if (it.key()=="asset_id" || it.key()=="variant") {
                if (!it.value().isString() || it.value().toString().isEmpty() || it.value().toString().toUtf8().size()>(it.key()=="variant"?128:256)) return "Invalid inspection identity";
            } else return "Unknown inspection configuration field: "+it.key();
        }
        const auto suffix=QFileInfo(path).suffix().toLower();
        if (options["enabled"].toBool() && suffix!="glb" && suffix!="gltf")
            return "Component inspection currently supports GLB and glTF models";
    }
    if (c.contains("image_view")) {
        if (kind!="image" || !c["image_view"].isObject()) return "image_view requires an image preview object";
        const auto view=c["image_view"].toObject(); const double zoom=view["zoom"].toDouble(-1);
        const auto pan=view["pan"].toArray();
        if (zoom<.05 || zoom>32 || pan.size()!=2) return "Invalid image view";
        for (const auto& value:pan) if (!value.isDouble() || !std::isfinite(value.toDouble()) || std::abs(value.toDouble())>1e6) return "Invalid image pan";
    }
    if (c.contains("camera")) {
        if ((kind!="model" && kind!="material") || !c["camera"].isObject()) return "camera requires a 3D preview object";
        const auto camera=c["camera"].toObject();
        for (const auto& key:{"position","focal","up"}) {
            const auto values=camera[key].toArray();
            if (values.size()!=3) return "Camera vectors must contain three numbers";
            for (const auto& value:values) if (!value.isDouble() || !std::isfinite(value.toDouble()) || std::abs(value.toDouble())>1e12) return "Invalid camera vector";
        }
        const double angle=camera["angle"].toDouble(-1), span=camera["parallel_span"].toDouble(-1);
        if (!std::isfinite(angle) || angle<=0 || angle>=180 || !std::isfinite(span) || span<=0 || span>1e12) return "Invalid camera scale";
        double distance=0, upLength=0;
        for (int i=0;i<3;++i) {
            const double d=camera["position"].toArray()[i].toDouble()-camera["focal"].toArray()[i].toDouble();
            distance+=d*d; const double u=camera["up"].toArray()[i].toDouble(); upLength+=u*u;
        }
        if (distance<1e-18 || upLength<1e-18) return "Degenerate camera";
    }
    QString id=c["id"].toString();
    if (id.isEmpty()) id=QUuid::createUuid().toString(QUuid::Id128).left(12);
    if (!isValidRegistryId(id)) return "ID must use letters, digits, underscores or dashes (max 64)";
    c["id"]=id;
    if (c.contains("toggle_with")) {
        const auto partner=c["toggle_with"].toString();
        if (kind!="image" || partner==id || !isValidRegistryId(partner))
            return "toggle_with requires the ID of a different image preview";
    }
    QString label=c["label"].toString(QFileInfo(path).fileName());
    if (label.size()>200) return "Label exceeds 200 characters";
    c["label"]=label;
    const auto command=c.value("command");
    if (!command.isUndefined() && !command.isArray()) return "command must be an argument array";
    if (command.toArray().size()>128) return "Too many command arguments";
    for (const auto& a : command.toArray()) if (!a.isString() || a.toString().isEmpty()) return "Command arguments must be nonempty strings";
    if (!command.toArray().isEmpty() && (!QFileInfo(c["cwd"].toString()).isAbsolute() || (!restore && !QFileInfo(c["cwd"].toString()).isDir()))) return "Generator requires an existing absolute cwd";
    if (c.contains("watch") && !c.value("watch").isArray()) return "watch must be a path array";
    if (c["watch"].toArray().size()>128) return "Too many watched source paths";
    QJsonArray sources;
    for (const auto& a : c["watch"].toArray()) {
        if (!a.isString() || !QFileInfo(a.toString()).isAbsolute() || (!restore && QFileInfo(a.toString()).isDir())) return "Watch paths must be absolute files (missing files are allowed)";
        sources.append(absolute(a.toString()));
    }
    c["watch"]=sources;
    const auto review=c.value("inspection").toObject().value("review").toString();
    if (!review.isEmpty()) {
        const auto identity=preview::inspection::pathIdentity(review);
        if (identity==preview::inspection::pathIdentity(path)) return "Review must be separate from the model output";
        for (const auto& source:sources)
            if (identity==preview::inspection::pathIdentity(source.toString())) return "Review files must not be generator inputs";
    }
    const auto inspection=c.value("inspection").toObject();
    if (inspection["enabled"].toBool()) {
        for (const auto& key:{"review","asset_id","variant"})
            if (inspection[key].toString().isEmpty()) return "Enabled inspection requires review, asset_id and variant; use inspect open";
    }
    auto maps=c.value("maps").toObject();
    for (auto i=maps.begin();i!=maps.end();++i) {
        if ((i.key()!="normal" && i.key()!="orm") || !i.value().isString() || !QFileInfo(i.value().toString()).isAbsolute()) return "Maps support absolute normal and ORM paths";
    }
    if (c.contains("maps") && !c.value("maps").isObject()) return "maps must be an object";
    if (c.contains("settings") && !c.value("settings").isObject()) return "settings must be an object";
    auto settings=c.value("settings").toObject();
    // Read registrations from the original four-camera implementation.
    if(settings.contains("quad_view")) {
        if(!settings["quad_view"].isBool())return "4 View requires a boolean";
        if(!settings.contains("four_view"))settings.insert("four_view",settings.value("quad_view"));
        settings.remove("quad_view");
    }
    static const QSet<QString> known{"edge_topology","four_view","grid","axes","edges","orthographic","nearest","light","background","shape","roughness","metallic","materials","textures","texture_quality","ovoxel_mode","lock_horizon","up_axis","front_axis","lighting","paused","muted","loop","triangles","animation","animation_speed","animation_stepped","animation_fps","animation_smooth_holds","preview_model","preview_shape","file_mode","file_wrap","file_context"};
    static const QSet<QString> edgeTopologies{"source","triangles"};
    static const QSet<QString> fileModes{"source","rendered","inline","split"};
    static const QSet<QString> shapes{"sphere","cube","plane"};
    static const QSet<QString> backgrounds{"dark","light","checker"};
    static const QSet<QString> frontAxes{"+x","-x","+y","-y","+z","-z"};
    static const QSet<QString> upAxes{"y","z"};
    static const QSet<QString> lightings{"studio","lightkit"};
    static const QSet<QString> ovoxelModes{"surface","cells","voxels","vertices"};
    static const QSet<QString> textureQualities{"original","preview"};
    for (auto i=settings.begin();i!=settings.end();++i) {
        const auto key=i.key();
        if (!known.contains(key)) return "Unknown setting: " + key;
        if(key=="edge_topology") {
            if((kind!="model" && kind!="material") || !edgeTopologies.contains(i.value().toString()))return "Edge topology requires a 3D preview and source or triangles";
        }
        else if(key=="four_view") {
            if((kind!="model" && kind!="material") || !i.value().isBool())return "4 View requires a 3D preview and boolean";
        }
        else if(key=="nearest" && i.value()=="auto") {
            if(kind!="image") return "Automatic filtering requires an image preview";
        }
        else if(key=="file_mode") {
            if(kind!="file" || !fileModes.contains(i.value().toString())) return "File mode requires a file preview and source, rendered, inline or split";
        }
        else if(key=="file_wrap" || key=="file_context") {
            if(kind!="file" || !i.value().isBool()) return "File display options require a file preview and boolean";
        }
        else if(key=="preview_model") {
            const auto model=i.value().toString();
            if(kind!="graph" || !i.value().isString() || model.size()>4096 || (!model.isEmpty() && (!QFileInfo(model).isAbsolute() || !model.endsWith(".glb",Qt::CaseInsensitive) || QFileInfo(model).isDir())))return "Graph preview model requires an absolute GLB file path or empty string";
        }
        else if(key=="preview_shape") {
            if(kind!="graph" || !shapes.contains(i.value().toString()))return "Graph preview shape must be sphere, cube or plane";
        }
        else if (key=="animation") {
            const double index=i.value().toDouble(-1);
            if (kind!="model" || !i.value().isDouble() || !std::isfinite(index) || index<0 || index>255 || std::floor(index)!=index)
                return "Animation clip requires a model and integer index from 0 to 255";
        }
        else if (key=="animation_fps") {
            const double fps=i.value().toDouble();
            if (kind!="model" || !i.value().isDouble() || !std::isfinite(fps) || fps<1 || fps>120 || std::floor(fps)!=fps)
                return "Animation frame rate requires a model and integer from 1 to 120";
        }
        else if (key=="animation_stepped") {
            if (kind!="model" || !i.value().isBool()) return "Stepped animation requires a model and boolean";
        }
        else if (key=="animation_smooth_holds") {
            if (kind!="model" || !i.value().isBool()) return "Interpolate holds requires a model and boolean";
        }
        else if (key=="animation_speed") {
            const double speed=i.value().toDouble();
            if (kind!="model" || !i.value().isDouble() || !std::isfinite(speed) || speed<preview::MinAnimationSpeed || speed>preview::MaxAnimationSpeed)
                return "Animation speed requires a model and a value from 0.001 to 16";
        }
        else if (key=="background") { if (!backgrounds.contains(i.value().toString())) return "Invalid background"; }
        else if (key=="shape") { if (!shapes.contains(i.value().toString())) return "Invalid material shape"; }
        else if (key=="front_axis") {
            if (kind!="model" || !frontAxes.contains(i.value().toString())) return "Front axis requires a model and signed x, y or z";
        }
        else if (key=="up_axis") { if (!upAxes.contains(i.value().toString())) return "Up axis must be y or z"; }
        else if (key=="lighting") { if (!lightings.contains(i.value().toString())) return "Lighting must be studio or lightkit"; }
        else if (key=="ovoxel_mode") {
            if(kind!="model" || !ovoxelModes.contains(i.value().toString()))
                return "O-Voxel mode requires a model and surface, cells, voxels or vertices";
        }
        else if (key=="texture_quality") {
            if((kind!="model" && kind!="material") || !textureQualities.contains(i.value().toString()))
                return "Texture quality requires a 3D preview and original or preview";
        }
        else if (key=="light" || key=="roughness" || key=="metallic") {
            if (!i.value().isDouble() || i.value().toDouble()<0 || i.value().toDouble()>(key=="light"?5.0:1.0)) return "Invalid numeric setting";
        } else if (!i.value().isBool()) return "Boolean setting required: " + key;
    }
    if (c.contains("timeout") && (!c.value("timeout").isDouble() || c.value("timeout").toDouble()<1 || c.value("timeout").toDouble()>3600)) return "Timeout must be 1–3600 seconds";
    const auto front=settings.value("front_axis").toString();
    if (!front.isEmpty() && front.back()==settings.value("up_axis").toString("y").back()) return "Front axis must be perpendicular to up axis";
    c["command"]=command.toArray(); c["maps"]=maps; c["settings"]=settings;
    c["timeout"]=c.value("timeout").toDouble(120);
    return {};
}
QJsonObject Service::add(QJsonObject config, bool restore, bool makeCurrent, const QString& projectLabel,bool projectMetadataChanged,bool recoverPair) {
    const auto previousProjects=projects; const auto previousProjectOrder=projectOrder;
    bool committed=restore;
    const auto projectRollback=qScopeGuard([&] { if (!committed) { projects=previousProjects; projectOrder=previousProjectOrder; } });
    const auto oldComparison=comparison;
    const auto oldSelected=selected;
    if (!restore) config.remove("viewed");
    QString beforePath;
    const auto requestedKind=config.value("kind").toString("auto");
    const bool textPair=requestedKind=="file";
    if (config.contains("before") && (requestedKind=="auto" || requestedKind=="image" ||
        (textPair && (!restore || recoverPair)))) {
        const auto after=config.value("path").toString();
        const auto before=config.value("before").toString();
        if (before.size()>4096 || !QFileInfo(before).isAbsolute()) return failure("Before requires an absolute file path");
        if (QFileInfo(after).isAbsolute()) {
            const bool afterRaster=rasterComparisonInput(after,!textPair);
            const bool beforeRaster=rasterComparisonInput(before,!textPair);
            if (afterRaster && beforeRaster && absolute(after)!=absolute(before)) {
                if (textPair) {
                    const auto invalid=validate(config,restore);
                    if (!invalid.isEmpty()) return failure(invalid);
                    auto settings=config.value("settings").toObject();
                    for (const auto* key:{"file_mode","file_wrap","file_context"}) settings.remove(key);
                    config["settings"]=settings;
                }
                if (config.contains("toggle_with")) return failure("Choose either before or toggle_with for an image pair");
                beforePath=absolute(before);
                config.remove("before");
                config["kind"]="image";
            } else if (!textPair && (requestedKind=="image" || afterRaster || beforeRaster ||
                       (imagePath(after) && !FilePreview::isTextPath(after)) ||
                       (imagePath(before) && !FilePreview::isTextPath(before)))) {
                return failure("An image pair requires two distinct readable raster images");
            }
        }
    }
    const QString error=validate(config,restore);
    if (!error.isEmpty()) return failure(error);
    const QString id=config["id"].toString();
    const auto partnerId=beforePath.isEmpty()?QString():beforeImageId(id);
    if (!partnerId.isEmpty()) config["toggle_with"]=partnerId;
    if (!entries.contains(id) && entries.size()>=MaxPreviewRegistrations) return previewLimitReached();
    auto prior=entries.value(id);
    const bool existing=bool(prior);
    QJsonObject old=prior?prior->config:QJsonObject{};
    if(backgroundPublication && prior && protectsEntry(id)) {
        if(config["path"]!=old["path"] || config["kind"]!=old["kind"] || config.value("before")!=old.value("before") ||
           (config.contains("project") && config["project"]!=old.value("project")))
            return failure("This preview is in use. Send the new source with a separate preview ID.");
        for(const auto* field:{"camera","image_view","settings","inspection"}) {
            if(old.contains(field))config[field]=old[field]; else config.remove(field);
        }
    }
    if (!restore && config.value("inspection").toObject()["enabled"].toBool() && inspectionId!=id)
        return failure("Use inspect open to enter inspection before reconnecting an enabled registration");
    if (!restore) {
        if (old.value("viewed").toBool() && old["path"]==config["path"] && old["kind"]==config["kind"] &&
            old.value("before")==config.value("before")) config["viewed"]=true;
        if (!config.contains("codex") && !config.contains("agy")) {
            for (const auto* key:{"codex","agy"}) if (old.contains(key)) config[key]=old[key];
        }
        if (!config.contains("project") && old.contains("project")) config["project"]=old.value("project");
        auto settings=preferences.value(preferenceGroup(config["kind"].toString())).toObject();
        // Reconnecting the same asset keeps its inspection choices. Explicit
        // registration options still win over remembered preferences.
        if (existing && old["kind"]==config["kind"]) {
            if (!config.contains("camera") && old.contains("camera")) config["camera"]=old["camera"];
            if (!config.contains("image_view") && old.contains("image_view")) config["image_view"]=old["image_view"];
            if (!config.contains("inspection") && old["path"]==config["path"] && old.contains("inspection")) config["inspection"]=old["inspection"];
            const auto previous=old["settings"].toObject();
            for (auto i=previous.begin();i!=previous.end();++i) settings[i.key()]=i.value();
        }
        const auto explicitSettings=config["settings"].toObject();
        for (auto i=explicitSettings.begin();i!=explicitSettings.end();++i) settings[i.key()]=i.value();
        config["settings"]=settings;
        if (existing && preview::frameChanged(old["settings"].toObject(),settings)) config.remove("camera");
        const auto invalid=validate(config);
        if (!invalid.isEmpty()) return failure(invalid);
    }
    const auto project=config.value("project").toString();
    const auto partner=entries.value(partnerId);
    const auto oldPartner=partner?partner->config:QJsonObject{};
    QJsonObject partnerConfig;
    if (!partnerId.isEmpty()) {
        if (partnerId==id || (partner && (oldPartner["kind"]!="image" || oldPartner["toggle_with"]!=id)))
            return failure("Image pair ID is already in use");
        if (entries.size()+(!existing)+(!partner)>MaxPreviewRegistrations) return previewLimitReached();
        if (oldPartner["path"]==beforePath) partnerConfig=oldPartner;
        else {
            partnerConfig["settings"]=preferences.value("image").toObject();
            partnerConfig["label"]=QFileInfo(beforePath).fileName().left(200);
        }
        partnerConfig["id"]=partnerId;
        partnerConfig["kind"]="image";
        partnerConfig["path"]=beforePath;
        partnerConfig["toggle_with"]=id;
        for (const auto* key:{"project","codex","agy"}) {
            if (config.contains(key)) partnerConfig[key]=config.value(key); else partnerConfig.remove(key);
        }
        const auto invalid=validate(partnerConfig,restore);
        if (!invalid.isEmpty()) return failure(invalid);
        if (backgroundPublication && partner && protectsEntry(partnerId) &&
            (oldPartner["path"]!=partnerConfig["path"] || oldPartner.value("project")!=partnerConfig.value("project")))
            return failure("The before image is in use. Send the pair with a separate preview ID.");
    }
    bool projectMutated=false;
    if (!restore && !project.isEmpty()) {
        const auto existingProject=projects.value(project);
        const bool hasProject=existingProject.isObject();
        if (!hasProject && projects.size()>=MaxProjects) return projectLimitReached();
        auto metadata=hasProject
            ? existingProject.toObject()
            : QJsonObject{{QStringLiteral("label"),project},{QStringLiteral("current"),QString()}};
        if (!hasProject) { projectOrder.append(project); projectMutated=true; }
        if (!projectLabel.isEmpty() && metadata.value(QLatin1StringView("label")).toString()!=projectLabel) {
            metadata.insert(QStringLiteral("label"),projectLabel); projectMutated=true;
        }
        const auto existingCurrent=metadata.value(QLatin1StringView("current")).toString();
        if ((makeCurrent || existingCurrent.isEmpty()) && existingCurrent!=id) {
            metadata.insert(QStringLiteral("current"),id); projectMutated=true;
        }
        if (projectMutated) projects.insert(project,std::move(metadata));
    }
    const bool partnerChanged=!partnerId.isEmpty() && partnerConfig!=oldPartner;
    // Publish both image registrations in the same registry write. Keep the
    // existing before view alive until saving succeeds.
    if (partnerChanged) {
        if (partner) partner->config=partnerConfig;
        else {
            auto entry=std::make_shared<Entry>(); entry->config=partnerConfig;
            entries.insert(partnerId,entry); order.append(partnerId);
        }
    }
    const auto rollbackPartner=qScopeGuard([&] {
        if (committed || !partnerChanged) return;
        if (partner) partner->config=oldPartner;
        else { entries.remove(partnerId); order.removeOne(partnerId); }
    });
    const bool projectChanged=projectMetadataChanged || projectMutated;
    QJsonObject response{{"id",id}};
    if (!partnerId.isEmpty()) response["before_id"]=partnerId;
    auto refreshPartner=[&] {
        if (partner && partnerChanged && oldPartner["path"]!=beforePath) deactivate(partnerId);
    };
    auto unchanged=[&]() {
        if (projectChanged || partnerChanged) save();
        committed=true;
        refreshPartner();
        if (projectChanged || partnerChanged) reconcile();
        return success(response);
    };
    if (!restore && prior && config!=old) {
        auto oldContent=old, nextContent=config;
        for (const auto& key:{"codex","agy","project"}) { oldContent.remove(key); nextContent.remove(key); }
        if (oldContent==nextContent) {
            prior->config=config;
            try { save(); } catch (...) { prior->config=old; throw; }
            committed=true;
            refreshPartner();
            if (projectChanged || partnerChanged || old.value("project")!=config.value("project")) reconcile();
            return success(response);
        }
    }
    if (!restore && prior && config==old) {
        if (!prior->active) return unchanged();
        const bool building=prior->process && prior->process->state()!=QProcess::NotRunning;
        bool inputsCurrent=true;
        for (const auto& path:config["watch"].toArray())
            if (prior->stamps.value(path.toString())!=stamp(path.toString())) { inputsCurrent=false; break; }
        if (!prior->retries && inputsCurrent && (prior->status.startsWith("Live") || building) && currentPublication(*prior))
            return unchanged();
        if (prior->view && config["command"].toArray().isEmpty() &&
            !config.value("inspection").toObject()["enabled"].toBool() &&
            (config["kind"]=="model" || config["kind"]=="material")) {
            // Only the publication is stale: keep the native surface, worker
            // and last-good scene, as an explicit reload does. Destroying the
            // view here resets its counters and loses the visible fallback.
            auto result=unchanged();
            reload(id);
            return result;
        }
    }
    if (!prior) { prior=std::make_shared<Entry>(); entries[id]=prior; order.append(id); }
    prior->config=config;
    if (comparison.contains(id) && (comparisonGroup(config).isEmpty() ||
        comparisonGroup(config)!=comparisonGroup(entries[comparison[id==comparison.first()?1:0]]->config))) comparison.clear();
    if (selected.isEmpty() && !backgroundPublication) selected=id;
    if (!restore) {
        try { save(); }
        catch (const std::exception& e) {
            comparison=oldComparison;
            if (existing) prior->config=old;
            else { entries.remove(id); order.removeAll(id); selected=oldSelected; }
            return failure(e.what());
        }
        committed=true;
        if (existing) deactivate(id);
        refreshPartner();
        if (existing && preview::frameChanged(old["settings"].toObject(),config["settings"].toObject())) prior->inspectionView.remove("camera");
        if (old.value("inspection").toObject().value("review")!=config.value("inspection").toObject().value("review")) {
            prior->reviewDocument={}; prior->reviewDigest.clear(); prior->reviewStamp.clear();
            prior->reviewEstablished=false; prior->reviewRevision=0;
            prior->markerRevision.clear(); prior->markerDigest.clear();
        }
        if (inspectionId==id && !config.value("inspection").toObject()["enabled"].toBool()) inspectionId.clear();
        reconcile();
        if(existing && window)window->refreshOverview();
    }
    return success(response);
}
QJsonObject Service::describe(const Entry& e) const {
    QJsonObject result=e.config;
    result["viewed"]=e.config.value("viewed").toBool();
    result["selected"]=e.config["id"].toString()==selected;
    result["active"]=e.active; result["status"]=e.status;
    result["builds"]=e.builds; result["revisions"]=e.revisions;
    result["building"]=bool(e.process && e.process->state()!=QProcess::NotRunning);
    result["log"]=e.log;
    if (e.view) result["metrics"]=e.view->metrics();
    if (e.surface && window) {
        const auto position=e.surface->mapTo(window.get(),QPoint());
        result["viewport"]=QJsonObject{{"x",position.x()},{"y",position.y()},{"width",e.surface->width()},{"height",e.surface->height()}};
    }
    if (e.optionsButton && window) {
        const auto p=e.optionsButton->mapTo(window.get(),QPoint());
        result["controls"]=QJsonObject{{"options",QJsonObject{{"x",p.x()},{"y",p.y()},{"width",e.optionsButton->width()},{"height",e.optionsButton->height()}}}};
        const auto* reset=static_cast<PreviewCard*>(e.card)->reset;
        const auto resetPosition=reset->mapTo(window.get(),QPoint());
        auto controls=result["controls"].toObject();
        controls["reset"]=QJsonObject{{"x",resetPosition.x()},{"y",resetPosition.y()},
            {"width",reset->width()},{"height",reset->height()},{"visible",reset->isVisible()}};
        if (const auto* playback=static_cast<PreviewCard*>(e.card)->playback) {
            const auto videoControls=playback->describe(window.get());
            for (auto i=videoControls.begin();i!=videoControls.end();++i) controls[i.key()]=i.value();
        }
        if (const auto* animation=static_cast<PreviewCard*>(e.card)->animation) {
            const auto fields=animation->describe(window.get());
            for (auto i=fields.begin();i!=fields.end();++i) controls[i.key()]=i.value();
        }
        result["controls"]=controls;
        result["status_visible"]=e.statusLabel->isVisible();
        result["overlays"]=static_cast<PreviewCard*>(e.card)->overlays(window.get());
    }
    return result;
}
QJsonObject Service::select(const QString& id,bool updateViews,bool single,bool makeCurrent) {
    const auto e=entries.value(id);
    if(!e) return failure("Unknown preview: "+id);
    const auto project=e->config.value("project").toString();
    if (makeCurrent && (project.isEmpty() || !projects.contains(project))) return failure("Current preview must belong to a project");
    const auto oldProject=projects.value(project);
    const bool promote=makeCurrent && oldProject.toObject()["current"]!=id;
    if (!promote && selected==id && (!single || (layout=="single" && comparison.isEmpty() && inspectionId.isEmpty())) &&
        (layout!="single" || overviewIncludes(*this,id))) return success();
    if (window && !window->commitInspectionControls()) return failure("Could not apply the pending cut adjustment");
    const auto oldInspectionId=inspectionId;
    const auto inspected=entries.value(oldInspectionId);
    const auto inspectedConfig=inspected?inspected->config:QJsonObject{};
    QJsonObject departingView;
    if (inspected) {
        if (inspected->active && inspected->view) {
            QString error; const auto state=inspected->view->inspect({{"action","state"}},error);
            if (error.isEmpty()) {
                for (const auto& key:{"cuts","hidden","selected","selection","revision","dependency_revision","orthographic"})
                    if (state.contains(key)) departingView[key]=state[key];
                const auto camera=inspected->view->cameraState();
                if (!camera.isEmpty()) { departingView["camera"]=camera; inspected->config["camera"]=camera; }
            }
        }
        auto options=inspected->config.value("inspection").toObject(); options["enabled"]=false;
        inspected->config["inspection"]=options;
    }
    inspectionId.clear();
    const auto previous=selected; selected=id;
    const auto previousLayout=layout;
    const auto previousFilter=projectFilterId;
    const auto previousIncomingOnly=overviewIncomingOnly;
    if (single) layout="single";
    // A single preview must remain reachable by its picker and arrows, even
    // when it was opened from outside the current category or incoming filter.
    if (layout=="single" && !overviewIncludes(*this,id)) {
        projectFilterId.clear();
        if (!overviewIncludes(*this,id)) overviewIncomingOnly=false;
    }
    const auto oldComparison=comparison;
    if (single || (!comparison.isEmpty() && !comparison.contains(id))) comparison.clear();
    if (promote) { auto metadata=oldProject.toObject(); metadata["current"]=id; projects[project]=metadata; }
    try { save(); } catch (...) {
        selected=previous; layout=previousLayout; projectFilterId=previousFilter; overviewIncomingOnly=previousIncomingOnly; comparison=oldComparison; inspectionId=oldInspectionId;
        if (promote) projects[project]=oldProject;
        if (inspected) inspected->config=inspectedConfig;
        throw;
    }
    if (inspected && !departingView.isEmpty()) inspected->inspectionView=departingView;
    if (previous!=id && !previous.isEmpty()) {
        selectionHistory.removeAll(previous);
        selectionHistory.append(previous);
        selectionHistory.removeAll(id);
    }
    // A visible card only needs its selection state updated.
    // Retain its existing layout and native input focus.
    if(updateViews) {
        if (window && layout=="overview" && previousLayout==layout && !promote && !window->isolatesPreview() &&
            oldInspectionId.isEmpty() && oldComparison.isEmpty() && window->overviewVisible() &&
            window->overview->selectedId()==id) {
            // The grid has already moved the highlight and revealed the tile.
            window->navigation(true);
        } else if (!promote && oldInspectionId.isEmpty() && previousLayout==layout && e->active && comparison==oldComparison && window) {
            const auto oldTargets=preloader.targetPaths();
            window->navigation(); preloadReturnTarget();
            if (preloader.targetPaths()!=oldTargets) watchers();
        }
        else {
            const auto old=entries.value(previous);
            const bool step=window && window->isVisible() && !window->isMinimized() &&
                !promote && !backgroundPublication && !previousIncomingOnly && !overviewIncomingOnly && !window->isolatesPreview() &&
                previousLayout==layout && (layout=="single" || layout=="gallery") &&
                oldComparison.isEmpty() && oldInspectionId.isEmpty() && previousFilter==projectFilterId &&
                old && old->active && !e->active && overviewIncludes(*this,id);
            reconcileViews(step?previous:QString());
        }
    }
    return success();
}
qsizetype Service::closedPreviewCount() const {
    qsizetype count=0;
    for (const auto& action:closeHistory) count+=action.entries.size();
    return count;
}

Service::CloseAction Service::prepareClose(const QStringList& oldOrder, const QString& oldSelected,
                                           const QJsonObject& oldProjects, const QStringList& oldProjectOrder) const {
    CloseAction action{{},{},oldSelected,oldProjects,oldProjectOrder};
    if (oldOrder.size()>order.size()) action.entries.reserve(oldOrder.size()-order.size());
    qsizetype kept=0;
    for (qsizetype index=0; index<oldOrder.size(); ++index) {
        const auto& id=oldOrder[index];
        if (kept<order.size() && order[kept]==id) {
            ++kept;
            continue;
        }
        if (const auto it=entries.constFind(id); it!=entries.cend())
            action.entries.append({(*it)->config,index});
    }
    return action;
}

void Service::rememberClose(CloseAction action) {
    if (!action.entries.isEmpty() && action.incoming.isEmpty()) {
        for (qsizetype i=0; i<incoming.size(); ++i) {
            const auto target=incoming[i].toObject();
            if (noticeLabel(target).isEmpty()) action.incoming.append({target,incoming.size()-1-i});
        }
    }
    if (action.entries.isEmpty() && action.incoming.isEmpty()) return;
    closeHistory.append(std::move(action));
    auto count=closedPreviewCount();
    // Evict whole actions so even a full registry can be closed and reopened together.
    while (closeHistory.size()>MaxCloseActions || count>MaxPreviewRegistrations) {
        count-=closeHistory.first().entries.size();
        closeHistory.removeFirst();
    }
}

QJsonObject Service::reopenClosed() {
    while (!closeHistory.isEmpty()) {
        const auto& action=closeHistory.last();
        if (!inspectionId.isEmpty() && !action.entries.isEmpty())
            return failure("Return to Preview before reopening another asset");
        QList<ClosedEntry> restoring;
        restoring.reserve(action.entries.size());
        QSet<QString> missingProjects;
        QStringList ids;
        ids.reserve(action.entries.size());
        QString inspected;
        bool hasActionSelected=false;
        const auto kIdV=QLatin1StringView("id"), kProjectV=QLatin1StringView("project"), kParentV=QLatin1StringView("parent"), kInspectionV=QLatin1StringView("inspection"), kEnabledV=QLatin1StringView("enabled");
        for (auto closed:action.entries) {
            const auto id=closed.config.value(kIdV).toString();
            if (entries.contains(id)) continue;
            if (const auto invalid=validate(closed.config,true); !invalid.isEmpty()) return failure(invalid);
            const auto project=closed.config.value(kProjectV).toString();
            if (!project.isEmpty() && !projects.contains(project) && !missingProjects.contains(project)) {
                missingProjects.insert(project);
                const auto parent=action.projects.value(project)[kParentV].toString();
                if (!parent.isEmpty() && !projects.contains(parent)) missingProjects.insert(parent);
            }
            if (closed.config.value(kInspectionV)[kEnabledV].toBool()) inspected=id;
            if (id==action.selected) hasActionSelected=true;
            ids.append(id);
            restoring.append(std::move(closed));
        }
        if (restoring.isEmpty()) {
            QJsonArray restoredNotices;
            const auto nextIncoming=mergeClosedIncoming(action.incoming,&restoredNotices);
            if (restoredNotices.isEmpty()) {
                closeHistory.removeLast();
                continue;
            }
            if (!writeIncoming(nextIncoming,false))
                return failure("Could not restore incoming preview notifications");
            if (overviewIncomingOnly && (layout=="gallery" || layout=="single")) {
                const auto visibleIds=overviewOrder();
                if (!visibleIds.isEmpty() && !visibleIds.contains(selected)) {
                    const auto oldSelected=selected;
                    selected=visibleIds.contains(action.selected)?action.selected:visibleIds.first();
                    try { save(); } catch (...) { selected=oldSelected; }
                }
            }
            closeHistory.removeLast();
            reconcile();
            return success({{"id",selected},{"ids",QJsonArray{}},{"incoming",restoredNotices}});
        }
        if (entries.size()+restoring.size()>MaxPreviewRegistrations) return previewLimitReached();
        if (projects.size()+missingProjects.size()>MaxProjects) return projectLimitReached();

        const auto oldOrder=order, oldComparison=comparison, oldProjectOrder=projectOrder;
        const auto oldSelected=selected;
        const auto oldProjects=projects;
        auto rollback=qScopeGuard([&] {
            projects=oldProjects; projectOrder=oldProjectOrder;
            for (const auto& id:ids) entries.remove(id);
            order=oldOrder; selected=oldSelected; comparison=oldComparison;
        });
        if (!missingProjects.isEmpty()) {
            QStringList nextProjectOrder;
            nextProjectOrder.reserve(projectOrder.size()+missingProjects.size());
            QStringList restoredProjects;
            restoredProjects.reserve(missingProjects.size());
            qsizetype existingProjectIndex=0;
            for (qsizetype index=0; index<action.projectOrder.size(); ++index) {
                const auto& project=action.projectOrder[index];
                if (!missingProjects.contains(project)) continue;
                projects.insert(project,action.projects.value(project));
                restoredProjects.append(project);
                while (nextProjectOrder.size()<index && existingProjectIndex<projectOrder.size())
                    nextProjectOrder.append(projectOrder[existingProjectIndex++]);
                nextProjectOrder.append(project);
            }
            while (existingProjectIndex<projectOrder.size())
                nextProjectOrder.append(projectOrder[existingProjectIndex++]);
            projectOrder=std::move(nextProjectOrder);
            if (const auto invalid=validateProjectParentsBulk(projects,restoredProjects); !invalid.isEmpty())
                return failure(invalid);
        }
        QStringList nextOrder;
        nextOrder.reserve(order.size()+restoring.size());
        qsizetype existingOrderIndex=0;
        for (qsizetype index=0; index<restoring.size(); ++index) {
            const auto& closed=restoring[index];
            const auto& id=ids[index];
            auto entry=std::make_shared<Entry>();
            entry->config=closed.config;
            entries.insert(id,std::move(entry));
            while (nextOrder.size()<closed.index && existingOrderIndex<order.size())
                nextOrder.append(order[existingOrderIndex++]);
            nextOrder.append(id);
        }
        while (existingOrderIndex<order.size())
            nextOrder.append(order[existingOrderIndex++]);
        order=std::move(nextOrder);
        selected=hasActionSelected?action.selected:ids.last();
        if (!inspected.isEmpty()) selected=inspected;
        comparison.clear();
        save();
        rollback.dismiss();
        inspectionId=inspected;
        QJsonArray restoredNotices;
        if (!action.incoming.isEmpty()) {
            const auto nextIncoming=mergeClosedIncoming(action.incoming,&restoredNotices);
            if (!restoredNotices.isEmpty() && !writeIncoming(nextIncoming,false)) {
                restoredNotices={};
                if (window) window->reportError("Could not restore incoming preview notifications");
            }
        }
        closeHistory.removeLast();
        if (!selectionHistory.isEmpty()) {
            const QSet<QString> restoredSet(ids.cbegin(),ids.cend());
            selectionHistory.removeIf([&restoredSet](const QString& id) { return restoredSet.contains(id); });
        }
        if (!oldSelected.isEmpty()) {
            selectionHistory.removeAll(oldSelected);
            selectionHistory.append(oldSelected);
        }
        reconcile();
        QJsonObject result{{"id",selected},{"ids",QJsonArray::fromStringList(ids)}};
        if (!restoredNotices.isEmpty()) result["incoming"]=restoredNotices;
        return success(result);
    }
    if (window) window->navigation();
    return failure("No closed previews or notifications to reopen");
}

QJsonObject Service::request(const QJsonObject& r,bool agent) {
    const bool protect=agent && protectView;
    QScopedValueRollback<bool> publication(backgroundPublication,backgroundPublication || protect);
    const auto rememberCrashContext = [this,&r] {
        QJsonArray previews;
        const auto kId=QStringLiteral("id"), kPath=QStringLiteral("path"), kKind=QStringLiteral("kind"), kSettings=QStringLiteral("settings"), kStatus=QStringLiteral("status"), kActive=QStringLiteral("active");
        for (const auto& key:order) {
            const auto it=entries.constFind(key);
            if (it==entries.cend()) continue;
            const auto& entry=**it;
            if (!entry.active && key!=selected && !comparison.contains(key)) continue;
            previews.append(QJsonObject{{kId,key},{kPath,entry.config.value(QLatin1StringView("path"))},{kKind,entry.config.value(QLatin1StringView("kind"))},
                {kSettings,entry.config.value(QLatin1StringView("settings"))},{kStatus,entry.status},{kActive,entry.active}});
        }
        QJsonObject state{{QStringLiteral("selected"),selected},{QStringLiteral("comparison"),QJsonArray::fromStringList(comparison)},{QStringLiteral("layout"),layout},{QStringLiteral("previews"),std::move(previews)}};
        const auto method=r.value(QLatin1StringView("method")).toString();
        if (method!=QLatin1StringView("ping") && method!=QLatin1StringView("list"))
            state.insert(QStringLiteral("last_request"),QJsonObject{{QStringLiteral("method"),method},{kId,r.value(QLatin1StringView("id"))}});
        preview::CrashLog::context(state);
    };
    rememberCrashContext();
    const auto crashContextGuard=qScopeGuard(rememberCrashContext);
    try {
        const QString method=r["method"].toString(), id=r["id"].toString();
        if (const auto error=validateAgentOrigin(r); !error.isEmpty()) return failure(error);
        if (method=="capabilities") return success(preview::buildFeatures());
        if (method=="ping") return success({{"pid",qint64(QCoreApplication::applicationPid())},{"protocol",1},{"platform",QGuiApplication::platformName()}});
        if (method=="list") {
            QJsonArray rows; int active=0;
            for (const auto& key:order) {
                const auto it=entries.constFind(key);
                if (it==entries.cend()) continue;
                const auto& entry=**it;
                rows.append(describe(entry));
                active+=entry.active;
            }
            return success({{"entries",rows},{"selected",selected},{"layout",layout},{"active",active},{"grid_size",gridSize},
                {"presentation",window?window->presentation():QJsonObject{}},{"performance",runtimeTiming},{"cache",cache.metrics()},
                {"protect_agent_view",protectView},{"incoming",incoming},
                {"projects",projectRows()},{"project_grid_size",projectGridSize},{"group_projects",groupByProject},{"project_filter",projectFilterId},
                {"overview_unviewed_only",overviewUnviewedOnly},{"overview_incoming_only",overviewIncomingOnly},
                {"window_visible",bool(window && window->isVisible())},{"watched_files",watcher.files().size()},
                {"watched_directories",watcher.directories().size()},{"pid",qint64(QCoreApplication::applicationPid())},
                 {"platform",QGuiApplication::platformName()},{"options_open",bool(QApplication::activePopupWidget())},{"preferences",preferences},
                 {"theme",theme},{"effective_theme",Theme::effective()},{"close_behavior",closeBehavior},
                 {"close_target",closeTarget(selected)},{"preload",preloader.metrics()},
                 {"comparison",QJsonArray::fromStringList(comparison)},{"camera_sync",cameraSync},{"closed_count",closedPreviewCount()}});
        }
        const auto held=[] { return failure("The viewer is keeping the current view. Manage it in Asset Preview."); };
        if (protect) {
            if (method=="show") return success({{"deferred",true}});
            if (method=="hide" || method=="agent" || method=="codex" || method=="close_all" || method=="reopen" ||
                (method=="quit" && !r["restarting"].toBool()) ||
                (method=="restart_state" && r["action"]=="restore" && window && window->isVisible()) ||
                (method=="theme" && r.contains("mode")) || (method=="annotations" && r["action"]=="restore")) return held();
            const bool checkGridPrefix=layout=="grid" && comparison.isEmpty() && window && window->isVisible();
            const qsizetype gridPageStart=checkGridPrefix?(order.indexOf(selected)/pageSize())*pageSize():0;
            if (method=="remove") {
                if (protectsEntry(id)) return held();
                if (gridPageStart>0) {
                    const auto index=order.indexOf(id);
                    if (index>=0 && index<gridPageStart) return held();
                }
            }
            if ((method=="settings" || method=="seek" || method=="camera_view" ||
                 method=="animation_step" || method=="reload") && protectsEntry(id)) return held();
            if (method=="remove_many") {
                QSet<QString> protectedPrefix;
                if (gridPageStart>0) {
                    const qsizetype limit=std::min(gridPageStart,order.size());
                    protectedPrefix.reserve(limit);
                    for (qsizetype i=0; i<limit; ++i) protectedPrefix.insert(order[i]);
                }
                for (const auto& target:r.value(QLatin1StringView("ids")).toArray()) {
                    const auto targetId=target.toString();
                    if (protectsEntry(targetId) || protectedPrefix.contains(targetId)) return held();
                }
            }
            if (method=="inspect" && r["action"]!="open" && r["action"]!="state" && r["action"]!="parts") return held();
        }
        if (method=="cache") {
            const auto action=r["action"].toString("stats");
            if (action!="stats" && action!="clear" && action!="events") return failure("Cache action must be stats, events or clear");
            if (action=="events") {
                const int limit=r["limit"].toInt(64); const double after=r["after"].toDouble(0);
                if ((r.contains("limit") && (!r["limit"].isDouble() || r["limit"].toDouble()!=limit)) || limit<1 || limit>128 ||
                    (r.contains("after") && !r["after"].isDouble()) || !std::isfinite(after) || after<0 || after>9007199254740991.0 || std::floor(after)!=after)
                    return failure("Cache events require limit 1..128 and a nonnegative integer after sequence");
                auto result=cache.events(limit,quint64(after)); result["cache"]=cache.metrics(); return success(result);
            }
            if (action=="clear") { ++thumbnailEpoch; projectPreloadDelay.stop(); preloader.target(); cache.clear(true); watchers(); if (window) window->refreshOverview(true); }
            return success({{"cache",cache.metrics()}});
        }
        if (method=="close_behavior") {
            if (r.contains("mode")) {
                const auto mode=r["mode"];
                if (!mode.isString() || (mode!="left" && mode!="last")) return failure("Close behavior must be left or last");
                const auto previous=closeBehavior; closeBehavior=mode.toString();
                try { save(); } catch (...) { closeBehavior=previous; throw; }
                preloadReturnTarget(); watchers();
            }
            return success({{"close_behavior",closeBehavior},{"close_target",closeTarget(selected)}});
        }
        if (method=="theme") {
            if (r.contains("mode")) {
                if (!r["mode"].isString() || !Theme::valid(r["mode"].toString())) return failure("Theme must be auto, dark or light");
                const auto previous=theme;
                theme=r["mode"].toString();
                try { save(); } catch (...) { theme=previous; throw; }
                Theme::apply(theme);
            }
            return success({{"theme",theme},{"effective_theme",Theme::effective()}});
        }
        if (method=="defaults") {
            const auto group=r["group"].toString();
            if (!QSet<QString>{"image","video","audio","3d","file"}.contains(group)) return failure("Invalid defaults group");
            if (!r["settings"].isObject()) return failure("settings must be an object");
            auto remembered=preferences.value(group).toObject();
            const auto patch=r["settings"].toObject();
            if (patch.contains("four_view") || patch.contains("quad_view") || patch.contains("edge_topology")) return failure("4 View and edge topology are per-preview settings");
            if (patch.contains("front_axis")) return failure("Front axis is a per-model source setting");
            if (patch.contains("ovoxel_mode")) return failure("O-Voxel view is a per-model setting");
            if (patch.contains("animation") || patch.contains("animation_speed") || patch.contains("animation_stepped") || patch.contains("animation_fps") || patch.contains("animation_smooth_holds")) return failure("Animation transport choices are per-model settings");
            for (auto i=patch.begin();i!=patch.end();++i) remembered[i.key()]=i.value();
            QJsonObject config{{"path",statePath+"/preference-validation"},{"kind",group=="3d"?"model":group},{"settings",remembered}};
            const auto error=validate(config); if (!error.isEmpty()) return failure(error);
            const auto old=preferences; preferences[group]=remembered;
            try { save(); } catch (...) { preferences=old; throw; }
            return success();
        }
        if (method=="project") {
            if (r.value(QLatin1StringView("action")).toString()==QLatin1StringView("list")) return success({{QStringLiteral("projects"),projectRows()}});
            if (!isValidRegistryId(id)) return failure("Invalid project ID");
            if (const auto labelVal=r.value(QLatin1StringView("label")); !labelVal.isUndefined()) {
                const auto labelStr=labelVal.toString();
                if (!labelVal.isString() || labelStr.trimmed().isEmpty() || labelStr.size()>256) return failure("Project label must contain 1..256 characters");
            }
            if (const auto currentVal=r.value(QLatin1StringView("current")); !currentVal.isUndefined()) {
                const auto currentId=currentVal.toString();
                const auto entryIt=entries.constFind(currentId);
                if (!currentVal.isString() || entryIt==entries.cend() || (*entryIt)->config.value(QLatin1StringView("project")).toString()!=id)
                    return failure("Current preview must belong to the project");
            }
            const auto action=r.value(QLatin1StringView("action")).toString(QStringLiteral("upsert"));
            if (action!=QLatin1StringView("upsert") && action!=QLatin1StringView("remove")) return failure("Project action must be upsert, remove or list");
            if (const auto parentVal=r.value(QLatin1StringView("parent")); !parentVal.isUndefined()) {
                const auto invalid=validateProjectParent(id,parentVal);
                if (!invalid.isEmpty()) return failure(invalid);
            }
            if (protect && action==QLatin1StringView("remove") && id==projectFilterId) return held();
            const auto existingVal=projects.value(id);
            const bool hasProject=existingVal.isObject();
            if (action==QLatin1StringView("remove")) {
                if (!hasProject) return failure("Unknown project");
                const auto kProjectV=QLatin1StringView("project");
                for (const auto& entry:std::as_const(entries))
                    if (entry->config.value(kProjectV).toString()==id) return failure("Remove a project's previews before removing the project");
                const auto kParentV=QLatin1StringView("parent");
                for (const auto& value:std::as_const(projects))
                    if (value[kParentV].toString()==id) return failure("Remove or move the project's groups first");
            } else if (!hasProject && projects.size()>=MaxProjects) return projectLimitReached();
            const auto oldProjects=projects; const auto oldOrder=projectOrder; const auto oldFilter=projectFilterId;
            if (action==QLatin1StringView("remove")) {
                projects.remove(id); projectOrder.removeOne(id);
                if (projectFilterId==id) projectFilterId.clear();
            } else {
                auto metadata=hasProject
                    ? existingVal.toObject()
                    : QJsonObject{{QStringLiteral("label"),id},{QStringLiteral("current"),QString()}};
                if (!hasProject) projectOrder.append(id);
                if (const auto labelVal=r.value(QLatin1StringView("label")); !labelVal.isUndefined()) metadata.insert(QStringLiteral("label"),labelVal);
                if (const auto currentVal=r.value(QLatin1StringView("current")); !currentVal.isUndefined() && !protect) metadata.insert(QStringLiteral("current"),currentVal);
                if (const auto parentVal=r.value(QLatin1StringView("parent")); !parentVal.isUndefined()) metadata.insert(QStringLiteral("parent"),parentVal);
                projects.insert(id,std::move(metadata));
            }
            try { save(); } catch (...) { projects=oldProjects; projectOrder=oldOrder; projectFilterId=oldFilter; throw; }
            reconcile();
            auto result=protect && r.contains(QLatin1StringView("current")) ? notifyFiles({r.value(QLatin1StringView("current"))}) : success();
            result.insert(QStringLiteral("id"),id);
            result.insert(QStringLiteral("projects"),projectRows());
            return result;
        }
        if (method=="add") {
            if (r.contains(QLatin1StringView("make_current")) && !r.value(QLatin1StringView("make_current")).isBool()) return failure("make_current must be boolean");
            if (const auto labelVal=r.value(QLatin1StringView("project_label")); !labelVal.isUndefined()) {
                const auto labelStr=labelVal.toString();
                if (!labelVal.isString() || labelStr.trimmed().isEmpty() || labelStr.size()>256) return failure("Invalid project label");
            }
            const auto entryObj=r.value(QLatin1StringView("entry")).toObject();
            // The parent and group are part of the same registration transaction.
            const auto oldProjects=projects; const auto oldOrder=projectOrder;
            bool committed=false;
            bool parentMetadataChanged=false;
            const auto rollback=qScopeGuard([&] { if(!committed) { projects=oldProjects; projectOrder=oldOrder; } });
            if (const auto parentVal=r.value(QLatin1StringView("parent_project")); !parentVal.isUndefined()) {
                const auto parent=parentVal.toString();
                const auto groupVal=entryObj.value(QLatin1StringView("project"));
                const auto group=groupVal.toString();
                if (!parentVal.isString() || !isValidRegistryId(parent) || !groupVal.isString() || !isValidRegistryId(group))
                    return failure("A parent project requires valid project and group IDs");
                if (const auto parentLabelVal=r.value(QLatin1StringView("parent_project_label")); !parentLabelVal.isUndefined()) {
                    const auto parentLabel=parentLabelVal.toString();
                    if (!parentLabelVal.isString() || parentLabel.trimmed().isEmpty() || parentLabel.size()>256)
                        return failure("Invalid parent project label");
                }
                if (parent==group) return failure("Project parent must be a different existing project");
                const auto existingParent=projects.value(parent);
                const auto existingGroup=projects.value(group);
                const bool hasParent=existingParent.isObject();
                const bool hasGroup=existingGroup.isObject();
                const int needed=(!hasParent?1:0)+(!hasGroup?1:0);
                if (projects.size()+needed>MaxProjects) return projectLimitReached();
                auto parentMeta=hasParent
                    ? existingParent.toObject()
                    : QJsonObject{{QStringLiteral("label"),parent},{QStringLiteral("current"),QString()}};
                bool parentChanged=!hasParent;
                if (const auto parentLabelVal=r.value(QLatin1StringView("parent_project_label")); !parentLabelVal.isUndefined()) {
                    if (parentMeta.value(QLatin1StringView("label"))!=parentLabelVal) {
                        parentMeta.insert(QStringLiteral("label"),parentLabelVal);
                        parentChanged=true;
                    }
                }
                if (!hasParent) {
                    projects.insert(parent,parentMeta);
                    projectOrder.append(parent);
                    parentMetadataChanged=true;
                }
                const auto invalid=validateProjectParent(group,parent);
                if (!invalid.isEmpty()) return failure(invalid);
                if (hasParent && parentChanged) {
                    projects.insert(parent,std::move(parentMeta));
                    parentMetadataChanged=true;
                }
                auto groupMeta=hasGroup
                    ? existingGroup.toObject()
                    : QJsonObject{{QStringLiteral("label"),group},{QStringLiteral("current"),QString()}};
                bool groupChanged=!hasGroup;
                if (!hasGroup) projectOrder.append(group);
                if (groupMeta.value(QLatin1StringView("parent")).toString()!=parent) {
                    groupMeta.insert(QStringLiteral("parent"),parent);
                    groupChanged=true;
                }
                if (groupChanged) {
                    projects.insert(group,std::move(groupMeta));
                    parentMetadataChanged=true;
                }
            } else if (r.contains(QLatin1StringView("parent_project_label"))) return failure("parent_project_label requires parent_project");
            auto result=add(entryObj,false,!protect && r.value(QLatin1StringView("make_current")).toBool(true),r.value(QLatin1StringView("project_label")).toString(),parentMetadataChanged);
            committed=result.value(QLatin1StringView("ok")).toBool();
            if (protect && committed) {
                auto notice=notifyFiles({result.value(QLatin1StringView("id"))});
                notice.insert(QStringLiteral("id"),result.value(QLatin1StringView("id")));
                if (result.contains(QLatin1StringView("before_id"))) notice.insert(QStringLiteral("before_id"),result.value(QLatin1StringView("before_id")));
                return notice;
            }
            return result;
        }
        if (method=="inspect") return inspectionRequest(r,protect);
        if (method=="annotations") return annotationRequest(r);
        if (method=="restart_state") return restartRequest(r);
        if (method=="reopen") return reopenClosed();
        if (method=="compare") {
            if (!protect && !inspectionId.isEmpty()) return failure("Return to Preview before starting a comparison");
            QStringList ids=comparison;
            if (r.contains("ids")) {
                if (!r["ids"].isArray()) return failure("Comparison IDs must be an array");
                ids.clear();
                for (const auto& value:r["ids"].toArray()) {
                    const auto entry=entries.value(value.toString());
                    if (!value.isString() || !entry || comparisonGroup(entry->config).isEmpty() || ids.contains(value.toString()) ||
                        (!ids.isEmpty() && comparisonGroup(entry->config)!=comparisonGroup(entries[ids.first()]->config))) return failure("Comparison requires two distinct images or two 3D previews");
                    ids.append(value.toString());
                }
                if (!ids.isEmpty() && ids.size()!=2) return failure("Comparison requires two previews");
            }
            if (r.contains("camera_sync") && !r["camera_sync"].isBool()) return failure("camera_sync must be boolean");
            if (protect) {
                if (ids.size()!=2) return held();
                return notifyIncoming({{"method","compare"},{"ids",QJsonArray::fromStringList(ids)},{"camera_sync",r["camera_sync"].toBool(cameraSync)}});
            }
            const auto oldIds=comparison; const auto oldSelected=selected; const bool oldSync=cameraSync;
            comparison=ids; cameraSync=r["camera_sync"].toBool(cameraSync);
            if (!ids.isEmpty() && !ids.contains(selected)) selected=ids.first();
            try { save(); } catch (...) { comparison=oldIds; selected=oldSelected; cameraSync=oldSync; throw; }
            reconcile(); if (cameraSync) syncCamera(selected);
            return success();
        }
        if (method=="close_all") {
            const auto previousOrder=order; const auto previousSelected=selected;
            const auto oldComparison=comparison;
            const auto oldProjects=projects; const auto oldProjectOrder=projectOrder;
            order.clear(); selected.clear(); comparison.clear(); projects={}; projectOrder.clear();
            try { save(); } catch (...) { order=previousOrder; selected=previousSelected; comparison=oldComparison; projects=oldProjects; projectOrder=oldProjectOrder; throw; }
            auto closed=prepareClose(previousOrder,previousSelected,oldProjects,oldProjectOrder);
            selectionHistory.clear();
            inspectionId.clear();
            // Persist first so failed saves leave running previews intact.
            for (const auto& id:previousOrder) deactivate(id);
            entries.clear();
            rememberClose(std::move(closed));
            cache.clear(false,"close_all"); reconcile(); return success();
        }
        if (method=="remove_many") {
            const auto rawIdsVal=r.value(QLatin1StringView("ids"));
            const auto rawIds=rawIdsVal.toArray();
            if (!rawIdsVal.isArray() || rawIds.isEmpty() || rawIds.size()>MaxPreviewRegistrations)
                return failure(QStringLiteral("Close selected requires 1 to %1 preview IDs").arg(MaxPreviewRegistrations));
            QSet<QString> ids;
            ids.reserve(rawIds.size());
            for (const auto& value:rawIds) {
                if (!value.isString()) return failure("Unknown preview in close selection");
                const auto itemId=value.toString();
                if (!entries.contains(itemId)) return failure("Unknown preview in close selection");
                ids.insert(itemId);
            }
            const auto previousOrder=order, previousComparison=comparison;
            const auto previousSelected=selected;
            const auto oldProjects=projects; const auto oldProjectOrder=projectOrder;
            order.removeIf([&ids](const QString& id) { return ids.contains(id); });
            if (ids.contains(selected)) {
                selected.clear();
                if (closeBehavior=="last") for (auto it=selectionHistory.crbegin();it!=selectionHistory.crend();++it)
                    if (!ids.contains(*it) && entries.contains(*it)) { selected=*it; break; }
                const auto index=previousOrder.indexOf(previousSelected);
                for (qsizetype i=index-1;selected.isEmpty() && i>=0;--i)
                    if (!ids.contains(previousOrder[i])) selected=previousOrder[i];
                if (selected.isEmpty()) selected=order.value(0);
            }
            if (std::any_of(comparison.cbegin(),comparison.cend(),[&ids](const QString& id) { return ids.contains(id); })) comparison.clear();
            try { save(); } catch (...) { order=previousOrder; selected=previousSelected; comparison=previousComparison; throw; }
            auto closed=prepareClose(previousOrder,previousSelected,oldProjects,oldProjectOrder);
            selectionHistory.removeIf([&ids](const QString& id) { return ids.contains(id); });
            selectionHistory.removeAll(selected);
            for (const auto& id:previousOrder) if (ids.contains(id)) { deactivate(id); entries.remove(id); }
            rememberClose(std::move(closed));
            if (ids.contains(inspectionId)) inspectionId.clear();
            if (order.isEmpty()) cache.clear(false,"close_all");
            reconcile(); return success();
        }
        if (method=="open") {
            const auto rawPathsVal=r.value(QLatin1StringView("paths"));
            const auto rawPaths=rawPathsVal.toArray();
            if (!rawPathsVal.isArray() || rawPaths.size()>MaxPreviewRegistrations)
                return failure(QStringLiteral("Open requires an array of at most %1 file paths").arg(MaxPreviewRegistrations));
            QStringList paths;
            paths.reserve(rawPaths.size());
            QHash<QString,QJsonObject> candidates;
            QHash<QString,QString> byPath;
            byPath.reserve(order.size()+rawPaths.size());
            QSet<QString> allocated;
            allocated.reserve(order.size()+rawPaths.size());
            const auto kPathV=QLatin1StringView("path");
            for (const auto& id:order) {
                const auto it=entries.constFind(id);
                if (it==entries.cend()) continue;
                const auto path=(*it)->config.value(kPathV).toString();
                if (!byPath.contains(path)) byPath.insert(path,id);
                allocated.insert(id);
            }
            // Validate the whole batch before registering anything. Reopening
            // an existing path must preserve its generator, settings and camera.
            for (const auto& value:rawPaths) {
                if (!value.isString()) return failure("Open requires absolute file paths");
                const auto rawPath=value.toString();
                if (rawPath.isEmpty() || !QFileInfo(rawPath).isAbsolute())
                    return failure("Open requires absolute file paths");
                const auto path=absolute(rawPath);
                if (QFileInfo(path).isDir()) return failure("Open requires files, not directories");
                paths.append(path);
                if (!byPath.contains(path)) {
                    QJsonObject config{{QStringLiteral("path"),path}};
                    for (const auto* key:{"codex","agy"}) if (r.contains(QLatin1StringView(key))) config[QLatin1StringView(key)]=r.value(QLatin1StringView(key));
                    auto error=validate(config);
                    if (!error.isEmpty()) return failure(error);
                    config.insert(QStringLiteral("settings"),preferences.value(preferenceGroup(config.value(QLatin1StringView("kind")).toString())).toObject());
                    error=validate(config);
                    if (!error.isEmpty()) return failure(error);
                    auto candidateId=config.value(QLatin1StringView("id")).toString();
                    while (allocated.contains(candidateId)) {
                        candidateId=QUuid::createUuid().toString(QUuid::Id128).left(12);
                        config.insert(QStringLiteral("id"),candidateId);
                    }
                    allocated.insert(candidateId); byPath.insert(path,candidateId);
                    candidates.insert(path,std::move(config));
                }
            }
            if (entries.size()+candidates.size()>MaxPreviewRegistrations) return previewLimitReached();
            QJsonArray ids;
            QStringList added;
            added.reserve(candidates.size());
            const auto previousOrder=order;
            QHash<QString,QJsonObject> previousConfigs;
            auto rollback=[&] {
                for (auto it=previousConfigs.begin();it!=previousConfigs.end();++it) entries[it.key()]->config=it.value();
                for (const auto& id:added) entries.remove(id);
                order=previousOrder;
            };
            const auto caller=agentOrigin(r);
            for (const auto& path:paths) {
                const auto id=byPath.value(path);
                const auto existingIt=entries.constFind(id);
                if (existingIt==entries.cend()) {
                    auto entry=std::make_shared<Entry>(); entry->config=candidates.value(path);
                    entries.insert(id,std::move(entry)); order.append(id); added.append(id);
                } else if (!caller.isEmpty() && agentOrigin((*existingIt)->config)!=caller) {
                    auto updated=(*existingIt)->config;
                    updated.remove(QLatin1StringView("codex")); updated.remove(QLatin1StringView("agy"));
                    updated.insert(r.contains(QLatin1StringView("agy"))?QStringLiteral("agy"):QStringLiteral("codex"),caller);
                    if (QJsonDocument(updated).toJson(QJsonDocument::Compact).size()>8192) {
                        rollback();
                        return failure("Preview configuration exceeds 8 KiB");
                    }
                    previousConfigs.insert(id,(*existingIt)->config);
                    (*existingIt)->config=std::move(updated);
                }
                ids.append(id);
            }
            const bool changedSelection=!protect && !ids.isEmpty() && selected!=ids.last().toString();
            try {
                if (changedSelection) {
                    // Selection publishes the complete staged registry once,
                    // before it changes any live views or generator ownership.
                    const auto result=select(ids.last().toString(),false);
                    if (!result["ok"].toBool()) { rollback(); return result; }
                } else if(!added.isEmpty() || !previousConfigs.isEmpty()) save();
            } catch(...) { rollback(); throw; }
            if (protect) {
                if (!added.isEmpty())reconcile();
                auto result=notifyFiles(ids); result["ids"]=ids;
                return result;
            }
            if (!caller.isEmpty()) fallbackAgentOrigin=caller;
            if(window && window->isVisible()) {
                window->present();
                if(!added.isEmpty() || changedSelection) reconcile();
            } else {
                const auto result=request({{"method","show"}});
                if (!result["ok"].toBool()) return result;
            }
            return success({{"ids",ids}});
        }
        if (method=="codex" || method=="agent") {
            if (!window || !window->isVisible()) return failure("Open Preview before using its Agent sidebar");
            const auto action=r["action"].toString();
            if (action=="open") window->openCodex();
            else if (action=="collapse") window->collapseCodex();
            else return failure("Agent action must be open or collapse");
            return success();
        }
        if (method=="show") {
            if (!agentOrigin(r).isEmpty()) fallbackAgentOrigin=agentOrigin(r);
            if (!window) window=std::make_unique<PreviewWindow>(this);
            window->present(); reconcile(); return success();
        }
        if (method=="hide") {
            if (window && window->isVisible() && !window->isMinimized())
                for (const auto& entry:entries) if (entry->active) rememberThumbnail(*entry);
            if (window) window->hide();
            reconcile(); return success();
        }
        if (method=="quit") {
#ifdef _WIN32
            if (activeSocket) {
                connect(activeSocket, &QLocalSocket::disconnected, qApp, &QCoreApplication::quit, Qt::QueuedConnection);
                QTimer::singleShot(250, qApp, &QCoreApplication::quit);
                return success();
            }
#endif
            QTimer::singleShot(0,qApp,&QCoreApplication::quit); return success();
        }
        if (method=="layout") {
            if (r.contains("layout") && !r["layout"].isString()) return failure("layout must be a string");
            QString next=r["layout"].toString(layout);
            if (next!="single" && next!="grid" && next!="overview" && next!="projects" && next!="gallery") return failure("Layout must be single, grid, overview, projects or gallery");
            const int size=r["grid_size"].toInt(gridSize);
            if (r.contains("grid_size") && (!r["grid_size"].isDouble() || r["grid_size"].toDouble()!=size || size<2 || size>4)) return failure("Grid size must be 2, 3 or 4");
            if (r.contains("group_projects") && !r["group_projects"].isBool()) return failure("group_projects must be boolean");
            if (r.contains("overview_unviewed_only") && !r["overview_unviewed_only"].isBool()) return failure("overview_unviewed_only must be boolean");
            if (r.contains("overview_incoming_only") && !r["overview_incoming_only"].isBool()) return failure("overview_incoming_only must be boolean");
            if (r["overview_unviewed_only"].toBool() && r["overview_incoming_only"].toBool()) return failure("overview_unviewed_only and overview_incoming_only cannot both be enabled");
            if (r.contains("selected") && (!r["selected"].isString() || (!r["selected"].toString().isEmpty() && !entries.contains(r["selected"].toString())))) return failure("Unknown preview: " + r["selected"].toString());
            if (r.contains("project_filter") && (!r["project_filter"].isString() || (!r["project_filter"].toString().isEmpty() && r["project_filter"]!="@ungrouped" && !projects.contains(r["project_filter"].toString())))) return failure("Unknown project filter");
            const int projectSize=r["project_grid_size"].toInt(projectGridSize);
            if (r.contains("project_grid_size") && (!r["project_grid_size"].isDouble() || r["project_grid_size"].toDouble()!=projectSize || (projectSize!=0 && (projectSize<2 || projectSize>4)))) return failure("Project grid size must be 0 (auto), 2, 3 or 4");
            if(protect) {
                QJsonObject target{{"method","layout"},{"layout",next}};
                for(const auto* key:{"grid_size","group_projects","project_filter","project_grid_size","overview_unviewed_only","overview_incoming_only","selected"})
                    if(r.contains(key))target[key]=r[key];
                return notifyIncoming(target);
            }
            const auto oldProjectSize=projectGridSize; const auto oldFilter=projectFilterId; const auto oldGrouping=groupByProject;
            const auto oldUnviewedOnly=overviewUnviewedOnly; const auto oldIncomingOnly=overviewIncomingOnly;
            const auto previous=layout; const auto previousSize=gridSize; const auto previousSelected=selected;
            const auto oldComparison=comparison;
            const auto oldInspectionId=inspectionId;
            const auto inspected=entries.value(inspectionId);
            const auto inspectedConfig=inspected?inspected->config:QJsonObject{};
            if ((next=="overview" || next=="projects" || next=="gallery") && inspected) {
                if (window && !window->commitInspectionControls()) return failure("Could not apply the pending cut adjustment");
                auto options=inspected->config.value("inspection").toObject(); options["enabled"]=false;
                inspected->config["inspection"]=options; inspectionId.clear();
            }
            layout=next; gridSize=size; projectGridSize=projectSize;
            groupByProject=r["group_projects"].toBool(groupByProject); projectFilterId=r["project_filter"].toString(projectFilterId);
            if (r.contains("overview_unviewed_only")) {
                overviewUnviewedOnly=r["overview_unviewed_only"].toBool();
                if (overviewUnviewedOnly) overviewIncomingOnly=false;
            }
            if (r.contains("overview_incoming_only")) {
                overviewIncomingOnly=r["overview_incoming_only"].toBool();
                if (overviewIncomingOnly) overviewUnviewedOnly=false;
            }
            if (r.contains("selected")) selected=r["selected"].toString();
            // Entering Single may reveal a selection outside the old filter,
            // but an explicitly supplied filter is the caller's current intent.
            if(next=="single" && entries.contains(selected) && !overviewIncludes(*this,selected)) {
                if(!r.contains("project_filter"))projectFilterId.clear();
                if(!r.contains("overview_incoming_only") && !overviewIncludes(*this,selected))overviewIncomingOnly=false;
            }
            if(next=="single" && r.contains("overview_incoming_only") && overviewIncomingOnly && !r.contains("selected") && !overviewIncludes(*this,selected)) {
                const auto ids=overviewOrder(); if(!ids.isEmpty())selected=ids.first();
            }
            if (r.contains("layout") || r.contains("grid_size")) comparison.clear();
            if(next=="gallery" && !overviewIncludes(*this,selected)) {
                const auto ids=overviewOrder(); selected=ids.isEmpty()?QString():ids.first();
            }
            try { save(); } catch (...) {
                projectGridSize=oldProjectSize; projectFilterId=oldFilter; groupByProject=oldGrouping;
                overviewUnviewedOnly=oldUnviewedOnly; overviewIncomingOnly=oldIncomingOnly;
                layout=previous; gridSize=previousSize; selected=previousSelected; comparison=oldComparison; inspectionId=oldInspectionId;
                if (inspected) inspected->config=inspectedConfig;
                throw;
            }
            reconcile(); return success();
        }
        if (method=="capture") {
            const QString path=r["path"].toString();
            if (!window || !window->isVisible()) return failure("Window must be open to capture");
            if (!QFileInfo(path).isAbsolute() || QFileInfo(path).exists()) return failure("Capture requires a new absolute file path");
            QImage capture=window->captureWindow();
            if (!capture.save(path,"PNG")) return failure("Cannot save capture");
            return success();
        }
        if (!entries.contains(id)) return failure("Unknown preview: " + id);
        auto e=entries[id];
        if (method=="remove") {
            const auto previousOrder=order; const auto previousSelected=selected;
            const auto oldComparison=comparison;
            const auto oldProjects=projects; const auto oldProjectOrder=projectOrder;
            const auto destination=selected==id?closeTarget(id):selected;
            order.removeOne(id);
            if (comparison.contains(id)) comparison.clear();
            selected=destination;
            try { save(); } catch (...) {
                order=previousOrder; selected=previousSelected; comparison=oldComparison; throw;
            }
            auto closed=prepareClose(previousOrder,previousSelected,oldProjects,oldProjectOrder);
            selectionHistory.removeAll(id);
            selectionHistory.removeAll(selected);
            deactivate(id); entries.remove(id);
            rememberClose(std::move(closed));
            if (inspectionId==id) inspectionId.clear();
            reconcile(); return success();
        }
        if (method=="select") {
            if (r.contains("make_current") && !r["make_current"].isBool()) return failure("make_current must be boolean");
            if(protect) {
                if(r["make_current"].toBool() && e->config.value("project").toString().isEmpty())return failure("Current preview must belong to a project");
                return notifyFiles({id});
            }
            return select(id,true,false,r["make_current"].toBool());
        }
        if (method=="zoom") return protect?notifyFiles({id}):select(id,true,true);
        if (method=="reload") {
            if (e->active) {
                if (e->view) e->view->reuseCachedPayload=false;
                if (!e->config.value("command").toArray().isEmpty()) { e->forceGeneratorReload=true; build(id); }
                else reload(id);
                if (e->view) e->view->reuseCachedPayload=true;
            }
            return success();
        }
        if (method=="camera_view") {
            const auto view=r["view"].toString();
            if (!e->view || (e->config["kind"]!="model" && e->config["kind"]!="material")) return failure("Camera views require a visible 3D preview");
            if (!QSet<QString>{"front","back","left","right","top","bottom","isometric"}.contains(view)) return failure("Invalid camera view");
            e->view->cameraView(view); return success();
        }
        if (method=="seek") {
            if ((!playbackKind(e->config["kind"].toString()) && e->config["kind"]!="model") || !e->view)
                return failure("Seek requires visible audio, video or an animated model");
            if (!r["seconds"].isDouble() || !std::isfinite(r["seconds"].toDouble()) || r["seconds"].toDouble()<0)
                return failure("Seek requires finite nonnegative seconds");
            QString error; return e->view->seek(r["seconds"].toDouble(),error)?success():failure(error);
        }
        if(method=="animation_step") {
            const auto direction=r["direction"].toDouble();
            if(e->config["kind"]!="model" || !e->view || !e->view->metrics()["seekable"].toBool()) return failure("Frame stepping requires a visible animated model");
            if(!r["direction"].isDouble() || (direction!=-1 && direction!=1)) return failure("Frame step direction must be -1 or 1");
            const auto paused=request({{"method","settings"},{"id",id},{"settings",QJsonObject{{"paused",true}}}});
            if(!paused["ok"].toBool())return paused;
            QString error;
            return e->view->stepAnimation(int(direction),e->config["settings"].toObject()["animation_fps"].toInt(12),error)?success():failure(error);
        }
        if (method=="settings") {
            auto config=e->config, settings=config["settings"].toObject();
            auto patch=r["settings"].toObject();
            if(patch.contains("quad_view")) {
                if(patch.contains("four_view"))return failure("Use four_view once");
                patch["four_view"]=patch.take("quad_view");
            }
            if (!r["settings"].isObject()) return failure("settings must be an object");
            if (patch.contains("animation") && e->view) {
                const auto clips=e->view->metrics()["animations"].toArray();
                if (!clips.isEmpty() && patch["animation"].toInt(-1)>=clips.size()) return failure("Animation clip is not available in this model");
            }
            if (inspectionId==id && (patch.contains("four_view") || patch.contains("edge_topology")))return failure("Return to Preview to change 4 View or edge topology");
            for (auto i=patch.begin();i!=patch.end();++i) settings[i.key()]=i.value();
            config["settings"]=settings; QString error=validate(config);
            if (!error.isEmpty()) return failure(error);
            const auto old=e->config;
            if (preview::frameChanged(old["settings"].toObject(),settings)) config.remove("camera");
            e->config=config;
            const auto previousPreferences=preferences;
            const auto group=preferenceGroup(config["kind"].toString());
            auto remembered=preferences.value(group).toObject();
            for (auto i=patch.begin();i!=patch.end();++i) {
                const bool animationSetting=config["kind"]=="model" &&
                    (i.key()=="animation" || i.key()=="animation_speed" || i.key()=="animation_stepped" || i.key()=="animation_fps" || i.key()=="animation_smooth_holds" || i.key()=="paused" || i.key()=="loop");
                if (i.key()!="front_axis" && i.key()!="ovoxel_mode" && i.key()!="four_view" && i.key()!="edge_topology" && !animationSetting) remembered[i.key()]=i.value();
            }
            preferences[group]=remembered;
            try { save(); } catch (...) { e->config=old; preferences=previousPreferences; throw; }
            if (preview::frameChanged(old["settings"].toObject(),settings)) e->inspectionView.remove("camera");
            if (e->view) e->view->settings(config);
            if (e->card) status(*e,e->status);
            if (window) { window->refreshOverview(); watchers(); }
            return success();
        }
        return failure("Unknown method");
    } catch (const std::exception& e) { return failure(QString::fromUtf8(e.what())); }
}
void Service::status(Entry& e, const QString& text) {
    e.status=text;
    if(window)window->scheduleThumbnailPreparation();
    if (e.card) {
        auto* card=static_cast<PreviewCard*>(e.card);
        if(e.view && e.config["kind"]=="image")
            card->setImageInfo(comparison.isEmpty() && (layout=="single" || layout=="gallery"),e.view->metrics());
        card->setStatus(text,text + (e.log.isEmpty()?"":"\n\n"+e.log));
        card->updateTriangles(e.config,e.view?e.view->metrics():QJsonObject{});
        if (card->playback) card->setPlayback(e.config["settings"].toObject(),e.view?e.view->metrics():QJsonObject{},e.view?e.view->audioWaveform():nullptr);
        card->setAnimation(e.config["settings"].toObject(),e.view?e.view->metrics():QJsonObject{});
    }
}
QStringList Service::dependencies(const Entry& e) const {
    QStringList paths{e.config["path"].toString()};
    if(e.config.contains("before")) paths.append(e.config["before"].toString());
    if(e.config["kind"]=="graph")paths.append(MaterialGraph::dependencies(e.config["path"].toString()));
    for (const auto& p:e.config["watch"].toArray()) paths.append(p.toString());
    for (const auto& p:e.config["maps"].toObject()) paths.append(p.toString());
    const auto inspection=e.config.value("inspection").toObject();
    if (inspection["enabled"].toBool() && !inspection["review"].toString().isEmpty()) paths.append(inspection["review"].toString());
    paths.append(e.dependencyMetadata.paths(e.config["path"].toString()));
    paths.removeDuplicates();
    return paths.mid(0,256);
}
PublicationSnapshot Service::outputStamps(const Entry& entry) const {
    QStringList paths{entry.config["path"].toString()};
    if(entry.config.contains("before")) paths.append(entry.config["before"].toString());
    if(entry.config["kind"]=="graph")paths.append(MaterialGraph::dependencies(entry.config["path"].toString()));
    // Explicit watches can include imported dependencies that discovery misses.
    for (const auto& path:entry.config.value("watch").toArray()) paths.append(path.toString());
    for (const auto& path:entry.config["maps"].toObject()) paths.append(path.toString());
    paths.append(entry.dependencyMetadata.paths(entry.config["path"].toString()));
    PublicationSnapshot result;
    for (const auto& path:paths) result.stamps[path]=stamp(path);
    const auto kind=entry.config["kind"].toString();
    result.complete=kind!="model" || entry.dependencyMetadata.complete();
    QStringList images;
    if (kind=="image" || kind=="material") images.append(entry.config["path"].toString());
    if (kind=="material") for (const auto& path:entry.config["maps"].toObject()) images.append(path.toString());
    if (kind=="model") images.append(entry.dependencyMetadata.imagePaths());
    const QSet<QString> currentImages(images.begin(),images.end());
    for (auto i=entry.imageCoverage.begin();i!=entry.imageCoverage.end();)
        if (!currentImages.contains(i.key())) i=entry.imageCoverage.erase(i); else ++i;
    if (!result.complete) { entry.imageCoverage.clear(); return result; }
    for (const auto& path:images) {
        const auto source=result.stamps.value(path);
        auto cached=entry.imageCoverage.constFind(path);
        if (cached==entry.imageCoverage.cend() || cached->first!=source) {
            // Detect actual contents: SVG can decode under a raster suffix, and
            // material readers can follow sidecars such as MHD's raw pixels.
            static const QSet<QByteArray> standalone{"png","jpeg","jpg","webp","bmp","tiff","tif","exr","hdr"};
            QImageReader reader(path);
            const bool complete=QFileInfo(path).isFile() && standalone.contains(reader.format().toLower());
            if (source!=stamp(path)) { entry.imageCoverage.remove(path); result.complete=false; continue; }
            entry.imageCoverage[path]={source,complete};
            cached=entry.imageCoverage.constFind(path);
        }
        result.complete &= cached->second;
    }
    return result;
}
bool Service::currentPublication(const Entry& entry) const {
    return entry.publicationValid && entry.view && !entry.view->loading() &&
        entry.view->metrics()["loads"].toInt()>0 && entry.publishedOutputs==outputStamps(entry);
}
void Service::recordPublication(Entry& entry) {
    if (entry.pendingOutputs.stamps.isEmpty() || !entry.view || entry.view->loading() || entry.view->metrics()["loads"].toInt()<1) return;
    // Remember the camera of the first displayed frame as metadata, without
    // treating an automatic fit as user input that synchronizes another view.
    const auto kind=entry.config["kind"].toString();
    if ((kind=="model" || kind=="material") && !entry.config.value("inspection").toObject()["enabled"].toBool()) {
        const auto camera=entry.view->cameraState();
        if (!camera.isEmpty()) entry.config["camera"]=camera;
    }
    const auto current=outputStamps(entry);
    entry.publicationValid=entry.pendingOutputs.complete && current.complete && entry.pendingOutputs==current &&
        current.stamps.value(entry.config["path"].toString())!="missing";
    // A last-displayed thumbnail may use a best-effort dependency manifest.
    // Import reuse still requires publicationValid and complete coverage.
    if (entry.pendingOutputs.stamps==current.stamps) entry.publishedOutputs=current;
    if (entry.publicationValid) {
        entry.publishedOutputs=current;
        // A retry or explicit reload can publish before the debounced watcher
        // handles the same save. Acknowledge the exact imported output stamps,
        // while leaving generator inputs for changed() to process normally.
        QSet<QString> sources;
        for (const auto& path:entry.config.value("watch").toArray()) sources.insert(path.toString());
        for (auto i=current.stamps.begin();i!=current.stamps.end();++i)
            if (entry.stamps.contains(i.key()) && !sources.contains(i.key())) entry.stamps[i.key()]=i.value();
    }
    entry.pendingOutputs={};
    markViewedIfReady(entry);
}
void Service::markViewedIfReady(Entry& entry) {
    if (layout!="single" || !comparison.isEmpty() || !inspectionId.isEmpty() || entry.config.value("viewed").toBool() ||
        entry.config["id"].toString()!=selected || !entry.active || !window || window->isMinimized() ||
        !entry.surface || !entry.surface->isVisible() || !entry.view || entry.view->loading() ||
        entry.view->metrics()["loads"].toInt()<1) return;
    entry.config["viewed"]=true;
    try { save(); }
    catch (const std::exception& error) {
        entry.config.remove("viewed");
        window->reportError(QString::fromUtf8(error.what()));
    }
}
void Service::watchers() {
    const bool visible=window && window->isVisible() && !window->isMinimized();
    QSet<QString> extra;
    auto include=[&](const QString& path) {
        if (!path.isEmpty() && (!visible || !registeredPaths.contains(path))) extra.insert(path);
    };
    for (const auto& e:entries) if (e->active) {
        const auto paths=dependencies(*e);
        QMap<QString,QString> retained;
        for (const auto& p:paths) {
            retained[p]=e->stamps.contains(p)?e->stamps[p]:stamp(p);
            include(p);
        }
        e->stamps=retained;
    }
    if (visible) {
        // Warming watches registered source files/parents, never recursively scans.
        // Dependency watches belong only to visible or currently running jobs.
        for (const auto& id:window->thumbnailWatchIds()) {
            const auto e=window->thumbnailEntry(id); if (!e) continue;
            include(e->config.value("path").toString());
            for (const auto& p:std::as_const(e->thumbnailDependencies)) include(p);
        }
    }
    for(const auto& path:preloader.targetPaths()) include(path);
    const auto currentFiles=watcher.files(), currentDirs=watcher.directories();
    // A different active file usually needs exactly the same subscriptions.
    // Missing sources, failed installs and dropped watches must retry normally.
    if (visible && completeWatches && extra==extraWatches &&
        currentFiles==subscribedFiles && currentDirs==subscribedDirectories) return;
    completeWatches=false;
    subscribedFiles.clear(); subscribedDirectories.clear(); extraWatches.clear();
    const QSet<QString> currentFileSet(currentFiles.begin(),currentFiles.end());
    const QSet<QString> currentDirSet(currentDirs.begin(),currentDirs.end());
    preview::WatchPaths desired(currentFileSet,currentDirSet);
    const auto& files=desired.files;
    const auto& dirs=desired.directories;
    if (visible) for (const auto& path:std::as_const(registeredPaths)) desired.add(path);
    for (const auto& path:std::as_const(extra)) desired.add(path);
    QStringList remove;
    for (const auto& p:currentFiles) if (!files.contains(p)) remove.append(p);
    for (const auto& p:currentDirs) if (!dirs.contains(p)) remove.append(p);
    const bool removed=remove.isEmpty() || watcher.removePaths(remove).isEmpty();
    QStringList add;
    for (const auto& p:files) if (!currentFileSet.contains(p)) add.append(p);
    for (const auto& p:dirs) if (!currentDirSet.contains(p)) add.append(p);
    if (!add.isEmpty()) {
        const auto rejected=watcher.addPaths(add);
        if (!rejected.isEmpty()) {
            qWarning("Some watches could not be installed: %s",qPrintable(rejected.join(", ")));
            return;
        }
    }
    if (removed && visible && files.size()==registeredPaths.size()+extra.size()) {
        subscribedFiles=watcher.files();
        subscribedDirectories=watcher.directories();
        extraWatches=std::move(extra);
        completeWatches=true;
    }
}
void Service::changed() {
    if (window) window->refreshOverview();
    for (const auto& id:order) {
        auto e=entries[id]; if (!e->active) continue;
        bool dirty=false, source=false, output=false, reviewDirty=false;
        const auto review=e->config.value("inspection").toObject()["review"].toString();
        QSet<QString> sourcePaths;
        for (const auto& p:e->config.value("watch").toArray()) sourcePaths.insert(p.toString());
        for (auto i=e->stamps.begin();i!=e->stamps.end();++i) {
            const auto next=stamp(i.key());
            if (next!=i.value()) {
                if (!review.isEmpty() && i.key()==review) { reviewDirty=true; i.value()=next; continue; }
                dirty=true; source|=sourcePaths.contains(i.key()); output|=!sourcePaths.contains(i.key()); i.value()=next;
            }
        }
        if (reviewDirty) { e->reviewStamp.clear(); inspectionEvent(id); }
        if (dirty) {
            ++e->token; e->retries=0;
            if (source && !e->config.value("command").toArray().isEmpty()) build(id);
            if (output || !source || e->config.value("command").toArray().isEmpty()) {
                // A retry can begin importing this save before the debounced
                // watcher sees it. Keep that exact in-flight output; a newer
                // output or changed generator input must still supersede it.
                const bool importingCurrent=!source && e->view && e->view->loading() &&
                    e->pendingOutputs.complete && e->pendingOutputs==outputStamps(*e);
                if(!importingCurrent)reload(id);
            }
        }
    }
    preloadReturnTarget(); watchers();
}
void Service::reload(const QString& id) {
    auto e=entries.value(id); if (!e || !e->active || !e->view) return;
    QString error;
    if (!playbackKind(e->config["kind"].toString()) && QFileInfo(e->config["path"].toString()).size()>256*1024*1024) { status(*e,"File exceeds 256 MiB"); return; }
    const bool building=e->process && e->process->state()!=QProcess::NotRunning;
    e->publicationValid=false;
    e->pendingOutputs=outputStamps(*e);
    auto config=e->config;
    if (config.value("inspection").toObject()["enabled"].toBool()) config=inspectionConfig(*e);
    else if(e->previewResumeTime.isDouble()) {
        config["_animation_start"]=e->previewResumeTime;
        e->previewResumeTime=QJsonValue();
    }
    if (e->view->reload(config,error)) {
        recordPublication(*e);
        if (e->view->loading()) { status(*e,building?"Building · loading "+e->config["kind"].toString():"Loading · "+e->config["kind"].toString()); return; }
        ++e->revisions; e->retries=0; ++e->token;
        status(*e,(building?"Building · preview updated ":"Live · refreshed ") + QTime::currentTime().toString("HH:mm:ss"));
        if (inspectionId==id) inspectionEvent(id);
    }
    else {
        e->pendingOutputs={};
        status(*e,(building?"Building · waiting · ":"Waiting · ") + error);
        if (++e->retries<=3) {
            const auto token=e->token;
            QTimer::singleShot(200*(1<<e->retries),this,[this,id,token] {
                const auto e=entries.value(id); if (e && e->active && e->view && !e->view->loading() && e->token==token && !e->status.startsWith("Generator failed") && !e->status.startsWith("Generator timed out")) reload(id);
            });
        }
    }
}
void Service::stopBuilder(Entry& e) {
    if (e.deadline) e.deadline->stop();
    if (e.process) {
        disconnect(e.process.get(),nullptr,this,nullptr);
        const auto pid=e.process->property("groupPid").toLongLong();
        if (pid>0) {
#ifdef _WIN32
            e.process->terminate();
            e.process->waitForFinished(150);
            if (e.process->state()!=QProcess::NotRunning) { e.process->kill(); e.process->waitForFinished(150); }
#else
            ::kill(-pid,SIGTERM);
            e.process->waitForFinished(150);
            ::kill(-pid,SIGKILL);
            if (e.process->state()!=QProcess::NotRunning) { e.process->kill(); e.process->waitForFinished(150); }
#endif
        }
        e.process.reset();
    }
    e.rerun=false;
}
void Service::build(const QString& id) {
    auto e=entries.value(id); if (!e || !e->active || !e->view) return;
    if (e->process && e->process->state()!=QProcess::NotRunning) { e->rerun=true; return; }
    const auto args=e->config.value("command").toArray(); if (args.isEmpty()) { reload(id); return; }
    stopBuilder(*e);
    e->process=std::make_unique<QProcess>(); e->deadline=std::make_unique<QTimer>();
    e->deadline->setSingleShot(true); e->log.clear(); ++e->builds;
    auto* p=e->process.get();
    // Bundled Qt/Python/library paths belong to the viewer, not its generators.
    // Restore the caller's environment for project wrappers and host runtimes.
    auto generatorEnv=QProcessEnvironment::systemEnvironment();
    if (generatorEnv.contains("ASSET_PREVIEW_BUNDLE_ROOT")) {
        for (const auto* key:{"LD_LIBRARY_PATH","QT_PLUGIN_PATH","PYTHONHOME","PYTHONNOUSERSITE"}) {
            const QString original=QStringLiteral("ASSET_PREVIEW_ORIGINAL_")+QString::fromLatin1(key);
            const QString value=generatorEnv.value(original);
            if (value.isEmpty()) generatorEnv.remove(QString::fromLatin1(key));
            else generatorEnv.insert(QString::fromLatin1(key),value);
            generatorEnv.remove(original);
        }
        generatorEnv.remove("ASSET_PREVIEW_BUNDLE_ROOT");
        p->setProcessEnvironment(generatorEnv);
    }
    p->setWorkingDirectory(e->config["cwd"].toString()); p->setProcessChannelMode(QProcess::MergedChannels);
#ifdef _WIN32
    if (!preview::WindowsJob::bind(*p)) {
        e->process.reset();
        e->deadline.reset();
        e->forceGeneratorReload=false;
        status(*e,"Cannot start an isolated generator");
        return;
    }
#else
    p->setChildProcessModifier([] { if (::setsid()<0) _exit(126); });
#endif
    QStringList arguments; for (int i=1;i<args.size();++i) arguments.append(args[i].toString());
    connect(p,&QProcess::readyReadStandardOutput,this,[this,id] {
        auto e=entries.value(id); if (!e || !e->process) return;
        e->log=(e->log + QString::fromUtf8(e->process->readAllStandardOutput())).right(16384);
        status(*e,"Building · " + e->log.trimmed().section('\n',-1).left(110));
    });
    connect(p,&QProcess::errorOccurred,this,[this,id](QProcess::ProcessError error) {
        auto e=entries.value(id); if (!e || !e->process) return;
        if (error==QProcess::FailedToStart) { e->forceGeneratorReload=false; e->deadline->stop(); status(*e,"Generator failed · " + e->process->errorString()); }
    });
    connect(p,QOverload<int,QProcess::ExitStatus>::of(&QProcess::finished),this,[this,id](int code,QProcess::ExitStatus exit) {
        auto e=entries.value(id); if (!e || !e->active || !e->process) return;
        e->deadline->stop();
        // Retire descendants too, even if a generator exits before them.
        const auto pid=e->process->property("groupPid").toLongLong();
        if (pid>0) {
#ifndef _WIN32
            ::kill(-pid,SIGTERM); ::kill(-pid,SIGKILL);
#endif
            e->process->setProperty("groupPid",0);
        }
        e->log=(e->log+QString::fromUtf8(e->process->readAllStandardOutput())).right(16384);
        if (e->rerun) { e->rerun=false; QTimer::singleShot(0,this,[this,id] { build(id); }); return; }
        if (code==0 && exit==QProcess::NormalExit) {
            const bool reuse=!e->forceGeneratorReload && currentPublication(*e);
            e->forceGeneratorReload=false;
            if (reuse) status(*e,"Live · generator complete");
            else reload(id);
            QSet<QString> sources;
            for (const auto& p:e->config.value("watch").toArray()) sources.insert(p.toString());
            for (const auto& p:dependencies(*e)) if (!sources.contains(p)) e->stamps[p]=stamp(p);
            watchers();
        }
        else { e->forceGeneratorReload=false; status(*e,"Generator failed · exit " + QString::number(code)); }
    });
    connect(p,&QProcess::started,this,[this,id] {
        auto e=entries.value(id); if (!e || !e->process) return;
        e->process->setProperty("groupPid",e->process->processId());
        e->deadline->start(int(e->config["timeout"].toDouble(120)*1000));
    });
    connect(e->deadline.get(),&QTimer::timeout,this,[this,id] {
        auto e=entries.value(id); if (!e) return;
        e->forceGeneratorReload=false; stopBuilder(*e); status(*e,"Generator timed out");
    });
    status(*e,"Building · waiting for output");
    if (qEnvironmentVariableIsSet("ASSET_PREVIEW_FLATPAK")) {
        // Watch-bus sends SIGINT, which shell background jobs may ignore.
        // A host supervisor retires its separately owned child group instead.
        QFile helper(QCoreApplication::applicationDirPath()+"/../flatpak/host-generator.py");
        if (!helper.open(QIODevice::ReadOnly)) { status(*e,"Generator failed · missing host supervisor"); return; }
        arguments.prepend(args[0].toString());
        arguments.prepend(QString::fromUtf8(helper.readAll()));
        arguments.prepend("-c"); arguments.prepend("python3");
        arguments.prepend(QStringLiteral("--directory=")+e->config["cwd"].toString());
        arguments.prepend("--watch-bus"); arguments.prepend("--host");
        p->start("/usr/bin/flatpak-spawn",arguments);
    } else p->start(args[0].toString(),arguments);
}
void Service::syncCamera(const QString& id) {
    if (!cameraSync || comparison.size()!=2 || !comparison.contains(id) || syncingCamera) return;
    const auto source=entries.value(id), target=entries.value(comparison[id==comparison[0]?1:0]);
    if (!source || !target || !source->view || !target->view) return;
    if (comparisonGroup(source->config)=="image") {
        auto* image=dynamic_cast<ImageView*>(target->view);
        if (!image) return;
        const auto state=source->view->inspectionState();
        target->config["image_view"]=state;
        image->setImageView(state);
        if(target->card)static_cast<PreviewCard*>(target->card)->refreshZoom(state);
        return;
    }
    auto camera=source->view->cameraState(); const auto home=source->view->cameraHome(), targetHome=target->view->cameraHome();
    if (camera.isEmpty() || home.isEmpty() || targetHome.isEmpty() || target->view->cameraState().isEmpty()) return;
    syncingCamera=true;
    const auto settings=source->config["settings"].toObject(); auto targetSettings=target->config["settings"].toObject();
    for (const auto& key:{"orthographic","up_axis","front_axis","lock_horizon"}) if (settings.contains(key)) targetSettings[key]=settings[key]; else targetSettings.remove(key);
    if (targetSettings!=target->config["settings"].toObject()) { target->config["settings"]=targetSettings; target->view->settings(target->config); }
    auto radius=[](const QJsonObject& c) { double value=0; const auto p=c["position"].toArray(), f=c["focal"].toArray();
        for (int i=0;i<3;++i) value+=std::pow(p[i].toDouble()-f[i].toDouble(),2);
        return std::sqrt(value); };
    const double ratio=radius(targetHome)/std::max(1e-9,radius(home));
    const auto center=home["focal"].toArray(), targetCenter=targetHome["focal"].toArray();
    for (const auto& key:{"position","focal"}) {
        const auto values=camera[key].toArray(); QJsonArray moved;
        for (int i=0;i<3;++i) moved.append(targetCenter[i].toDouble()+(values[i].toDouble()-center[i].toDouble())*ratio);
        camera[key]=moved;
    }
    camera["parallel_span"]=camera["parallel_span"].toDouble()*ratio;
    target->config["camera"]=camera; target->view->setCameraState(camera);
    syncingCamera=false;
}
void Service::inspectionChanged(const QString& id,const QJsonObject& state,bool persist) {
    const auto entry=entries.value(id); if (!entry || !entry->active || state.isEmpty()) return;
    const auto key=entry->config["kind"].toString()=="image"?"image_view":"camera";
    entry->config[key]=state;
    if(entry->card && entry->config["kind"]=="image")static_cast<PreviewCard*>(entry->card)->refreshZoom(state);
    syncCamera(id);
    if (persist) {
        try { save(); }
        catch (const std::exception& error) { if (window) window->reportError(QString::fromUtf8(error.what())); }
    }
}
void Service::activate(const QString& id,QFrame* retained) {
    auto e=entries[id]; if (e->active) return;
    e->active=true; e->stamps.clear(); ++e->token;
    window->createCard(*e,retained);
    reload(id);
    if (!e->config.value("command").toArray().isEmpty()) build(id);
}
void Service::deactivate(const QString& id,bool retainCard) {
    auto e=entries.value(id); if (!e || !e->active) return;
    releasedViews=true;
    if (window && window->isVisible() && !window->isMinimized()) rememberThumbnail(*e);
    if (e->view && e->config.value("inspection").toObject()["enabled"].toBool()) {
        QString error; const auto state=e->view->inspect({{"action","state"}},error);
        if (error.isEmpty()) {
            for (const auto& key:{"cuts","hidden","selected","selection","revision","dependency_revision","orthographic","display"}) e->inspectionView[key]=state[key];
            e->inspectionView["camera"]=e->view->cameraState();
        }
    }
    e->active=false; ++e->token;
    e->publicationValid=false; e->pendingOutputs={}; e->publishedOutputs={}; e->forceGeneratorReload=false;
    e->dependencyMetadata.clear(); e->imageCoverage.clear();
    stopBuilder(*e);
    if (window && !retainCard) window->removeCard(*e);
    e->view=nullptr; e->surface=nullptr; e->statusLabel=nullptr; e->optionsButton=nullptr; e->card=nullptr; e->stamps.clear();
    status(*e,"Suspended");
    e->reviewDocument={}; e->reviewDigest.clear(); e->reviewStamp.clear(); e->markerDigest.clear(); e->markerRevision.clear();
}
QString Service::thumbnailKey(Entry& entry) {
    const auto path=entry.config["path"].toString();
    const auto kind=entry.config["kind"].toString();
    const auto source=preview::sourceCacheKey(entry.config.value("selection_thumbnail").toBool()?"selection-model-v1":
        kind=="file" || kind=="video"?"overview-content-v1":"overview-v2",path);
    if (source.isEmpty()) return {};
    // OBJ texture membership can change without touching the OBJ itself.
    // Refresh that bounded manifest before fingerprinting a background result.
    if(entry.thumbnailSource==source)for(auto it=entry.thumbnailManifests.cbegin();it!=entry.thumbnailManifests.cend();++it)
        if(stamp(it.key())!=it.value()) { entry.thumbnailSource.clear(); break; }
    if (entry.thumbnailSource!=source) {
        entry.thumbnailDependencies=dependencies(entry);
        entry.thumbnailSource=source;
        qsizetype bytes=0;
        for (const auto& p:entry.thumbnailDependencies) bytes+=p.toUtf8().size();
        entry.thumbnailUnavailable=entry.thumbnailDependencies.size()>64 || bytes>16*1024;
        if (entry.thumbnailUnavailable) entry.thumbnailDependencies.clear();
        entry.thumbnailManifests.clear();
        for(const auto& dependency:entry.thumbnailDependencies)
            if(dependency.endsWith(".mtl",Qt::CaseInsensitive))entry.thumbnailManifests[dependency]=stamp(dependency);
        if (!entry.active) { entry.dependencyMetadata.clear(); entry.imageCoverage.clear(); }
    }
    if (entry.thumbnailUnavailable) return {};
    QByteArray identity=source.toUtf8(); qsizetype pathBytes=0;
    if (entry.thumbnailDependencies.size()>64) return {};
    for (const auto& p:entry.thumbnailDependencies) {
        pathBytes+=p.toUtf8().size(); if (pathBytes>16*1024) return {};
        identity+='\0'+p.toUtf8()+'\0'+stamp(p).toUtf8();
    }
    QJsonObject visual;
    for (const auto& key:{"kind","settings","camera","image_view","maps","sample_model","inspection"}) visual[key]=entry.config.value(key);
    identity+=QJsonDocument(visual).toJson(QJsonDocument::Compact);
    const auto key=QString::fromLatin1(preview::sha256(identity).toHex());
    cache.identify(key,"thumbnail",path);
    return key;
}
void Service::rememberThumbnail(Entry& entry) {
    // These have canonical derivatives independent of reading/playback position.
    if(entry.config["kind"]=="file" || entry.config["kind"]=="video")return;
    if (!entry.view || !entry.surface || entry.view->loading()) return;
    const auto metrics=entry.view->metrics();
    if(metrics["loads"].toInt()<1 || metrics["command_pending"].toBool()) return;
    const auto current=outputStamps(entry);
    if (current.stamps!=entry.publishedOutputs.stamps || current.stamps.value(entry.config["path"].toString())=="missing") return;
    const auto key=thumbnailKey(entry); if (key.isEmpty()) return;
    QImage image;
    if (const auto* still=dynamic_cast<ImageView*>(entry.view)) {
        if (!cache.peekThumbnail(key).isNull()) return;
        image=still->thumbnail();
        // Gallery keeps the selected tile visible. A full-payload cache hit has
        // no separate decoder thumbnail; derive this one bounded copy from the
        // already decoded pixels instead of leaving that tile as a placeholder.
        if(image.isNull() && layout=="gallery")
            image=still->pixels();
        if(image.isNull())return;
    }
    else {
        const auto size=entry.surface->size()*entry.surface->devicePixelRatioF();
        if (metrics["frame_transport"]!="native_window" && qint64(size.width())*size.height()*4>16*1024*1024) return;
        QPointer<Service> guard(this); const auto id=entry.config["id"].toString();
        const auto epoch=thumbnailEpoch; const std::weak_ptr<Entry> registration=entries.value(id);
        entry.view->requestThumbnail({preview::PreviewCache::ThumbnailWidth,preview::PreviewCache::ThumbnailHeight},[guard,id,key,epoch,registration](QImage image) {
            if(!guard || epoch!=guard->thumbnailEpoch || !guard->window || !guard->window->isVisible() || guard->window->isMinimized())return;
            const auto entry=registration.lock();
            if(entry && guard->entries.value(id)==entry && key==guard->thumbnailKey(*entry))guard->cache.putThumbnail(key,std::move(image));
        });
        return;
    }
    if (key==thumbnailKey(entry)) cache.putThumbnail(key,std::move(image));
}
QString Service::closeTarget(const QString& id) const {
    const int index=order.indexOf(id);
    if (index<0 || order.size()<2) return {};
    if (closeBehavior=="last")
        for (auto it=selectionHistory.crbegin();it!=selectionHistory.crend();++it)
            if (*it!=id && entries.contains(*it)) return *it;
    return order.value(index>0?index-1:1);
}
void Service::preloadReturnTarget(bool settled) {
    if (!window || !window->isVisible() || window->isMinimized() || layout=="overview") {
        projectPreloadDelay.stop(); pendingProjectPreload.clear();
        preloader.target(); return;
    }
    auto id=layout=="projects"?QString():closeTarget(selected);
    if(layout!="projects") { projectPreloadDelay.stop(); pendingProjectPreload.clear(); }
    if(layout=="projects") {
        const auto current=entries.value(selected);
        if(current && current->active && !current->config.value("project").toString().isEmpty()) {
            const auto members=membersByProject.value(current->config.value("project").toString());
            const int at=members.indexOf(selected),next=at+projectDirection,other=at-projectDirection;
            if(next>=0 && next<members.size())id=members[next];
            else if(other>=0 && other<members.size())id=members[other];
        }
        for(const auto& entry:entries)if(entry->active && ((entry->view && entry->view->loading()) ||
            (entry->process && entry->process->state()!=QProcess::NotRunning)))id.clear();
    }
    const auto entry=entries.value(id);
    if (!entry || entry->active) {
        projectPreloadDelay.stop(); pendingProjectPreload.clear();
        preloader.target(); return;
    }
    if(layout=="projects") {
        if(settled && pendingProjectPreload!=id)return;
        if(!settled && preloader.targetId()!=id) {
            if(pendingProjectPreload!=id) {
                preloader.target(); pendingProjectPreload=id; projectPreloadDelay.start();
            }
            return;
        }
    }
    preloader.target(id,entry->config["kind"].toString(),entry->config["path"].toString(),dependencies(*entry));
}
QString Service::projectCurrent(const QString& project) const {
    const auto kProject=QLatin1StringView("project");
    if (!project.isEmpty()) {
        const auto current=projects.value(project)[QLatin1StringView("current")].toString();
        if (!current.isEmpty()) {
            const auto entryIt=entries.constFind(current);
            if (entryIt!=entries.cend() && (*entryIt)->config.value(kProject).toString()==project && order.contains(current))
                return current;
        }
    }
    for (auto it=order.crbegin();it!=order.crend();++it) {
        const auto entryIt=entries.constFind(*it);
        if (entryIt!=entries.cend() && (*entryIt)->config.value(kProject).toString()==project) return *it;
    }
    return {};
}
QString Service::validateProjectParent(const QString& id,const QJsonValue& value) const {
    if(!value.isString())return QStringLiteral("Project parent must be a project ID or an empty string");
    const auto parent=value.toString();
    if(parent.isEmpty())return {};
    const auto kParent=QLatin1StringView("parent");
    const auto parentMeta=projects.value(parent);
    if(parent==id || !parentMeta.isObject())return QStringLiteral("Project parent must be a different existing project");
    if(!parentMeta[kParent].toString().isEmpty())return QStringLiteral("Groups belong directly to a top-level project");
    if(!id.isEmpty() && projects.contains(id)) {
        for(const auto& metadata:projects)
            if(metadata[kParent].toString()==id)return QStringLiteral("A project containing groups cannot itself be a group");
    }
    return {};
}
QStringList Service::orderedProjects() const {
    if (projectOrder.size()<=1) return projectOrder;
    const auto kParent=QLatin1StringView("parent");
    QHash<QString,QStringList> children;
    QStringList roots;
    bool nested=false;
    for (qsizetype i=0; i<projectOrder.size(); ++i) {
        const auto& id=projectOrder[i];
        const auto parent=projects.value(id)[kParent].toString();
        if (parent.isEmpty()) {
            if (nested) roots.append(id);
        } else {
            if (!nested) {
                nested=true;
                roots.reserve(projectOrder.size());
                for (qsizetype j=0; j<i; ++j) roots.append(projectOrder[j]);
            }
            children[parent].append(id);
        }
    }
    if (!nested) return projectOrder;
    QStringList result;
    result.reserve(projectOrder.size());
    for (const auto& id : roots) {
        result.append(id);
        if (const auto it=children.constFind(id); it!=children.cend())
            result.append(*it);
    }
    return result;
}
bool Service::matchesProject(const QString& project,const QString& filter) const {
    if (filter.isEmpty()) return true;
    if (filter==QLatin1StringView("@ungrouped")) return project.isEmpty();
    return project==filter || (!project.isEmpty() && projects.value(project)[QLatin1StringView("parent")].toString()==filter);
}
QJsonArray Service::projectRows() const {
    const auto kId=QStringLiteral("id");
    const auto kLabel=QStringLiteral("label");
    const auto kCurrent=QStringLiteral("current");
    const auto kEntries=QStringLiteral("entries");
    const auto kParent=QStringLiteral("parent");
    const auto kParentLabel=QStringLiteral("parent_label");
    const auto kProjectV=QLatin1StringView("project");
    const auto kLabelV=QLatin1StringView("label");
    const auto kCurrentV=QLatin1StringView("current");
    const auto kParentV=QLatin1StringView("parent");

    struct RowState {
        QString id;
        QString label;
        QString savedCurrent;
        QString parent;
        QString parentLabel;
        QString lastMember;
        QJsonArray members;
        bool currentValid=false;
    };

    const qsizetype projectCount=projectOrder.size();
    QList<RowState> rows;
    rows.reserve(projectCount);
    QHash<QString,qsizetype> indexById;
    indexById.reserve(projectCount);
    QList<qsizetype> roots;
    QHash<QString,QList<qsizetype>> childrenByParent;
    bool nested=false;

    for (qsizetype i=0; i<projectCount; ++i) {
        const auto& id=projectOrder[i];
        const auto meta=projects.value(id).toObject();
        RowState row;
        row.id=id;
        row.label=meta.value(kLabelV).toString();
        row.savedCurrent=meta.value(kCurrentV).toString();
        row.parent=meta.value(kParentV).toString();
        if (row.parent.isEmpty()) {
            if (nested) roots.append(i);
        } else {
            if (!nested) {
                nested=true;
                roots.reserve(projectCount);
                for (qsizetype j=0; j<i; ++j) roots.append(j);
            }
            childrenByParent[row.parent].append(i);
        }
        indexById.insert(id,i);
        rows.append(std::move(row));
    }
    if (nested) {
        for (auto& row : rows) {
            if (!row.parent.isEmpty()) {
                if (const auto pit=indexById.constFind(row.parent); pit!=indexById.cend())
                    row.parentLabel=rows[*pit].label;
            }
        }
    }

    RowState ungrouped;
    ungrouped.label=QStringLiteral("Ungrouped");
    ungrouped.savedCurrent=ungroupedCurrent;

    QString lastProject;
    RowState* lastBucket=nullptr;
    for (const auto& asset : order) {
        const auto entryIt=entries.constFind(asset);
        if (entryIt==entries.cend()) continue;
        const auto& config=(*entryIt)->config;
        const auto project=config.value(kProjectV).toString();
        RowState* bucket=nullptr;
        if (project.isEmpty()) bucket=&ungrouped;
        else if (lastBucket && project==lastProject) bucket=lastBucket;
        else if (const auto idxIt=indexById.constFind(project); idxIt!=indexById.cend()) {
            bucket=&rows[*idxIt];
            lastProject=project;
            lastBucket=bucket;
        } else continue;
        bucket->members.append(QJsonObject{{kId,asset},{kLabel,config.value(kLabelV)}});
        bucket->lastMember=asset;
        if (!bucket->currentValid && asset==bucket->savedCurrent) bucket->currentValid=true;
    }

    QJsonArray result;
    auto emitRow=[&](RowState& row) {
        const QString& effectiveCurrent=row.currentValid?row.savedCurrent:row.lastMember;
        // Keys inserted in sorted order to avoid element shifts in QCborContainerPrivate.
        result.append(QJsonObject{
            {kCurrent,effectiveCurrent},
            {kEntries,std::move(row.members)},
            {kId,row.id},
            {kLabel,row.label},
            {kParent,row.parent},
            {kParentLabel,row.parentLabel},
        });
    };
    if (!nested) {
        for (auto& row : rows) emitRow(row);
    } else {
        for (const qsizetype rootIndex : roots) {
            emitRow(rows[rootIndex]);
            if (const auto cit=childrenByParent.constFind(rows[rootIndex].id); cit!=childrenByParent.cend()) {
                for (const qsizetype childIndex : *cit) emitRow(rows[childIndex]);
            }
        }
    }
    if (!ungrouped.members.isEmpty()) emitRow(ungrouped);
    return result;
}
QStringList Service::overviewOrder() const {
    const auto source=overviewIncomingOnly?incomingEntryIds():order;
    if (source.isEmpty()) return {};
    if (projectFilterId.isEmpty() && !groupByProject) return source;
    const auto kProject=QLatin1StringView("project");
    if (projectFilterId==QLatin1StringView("@ungrouped")) {
        QStringList result;
        result.reserve(source.size());
        for (const auto& id : source) {
            const auto it=entries.constFind(id);
            if (it!=entries.cend() && (*it)->config.value(kProject).toString().isEmpty())
                result.append(id);
        }
        return result;
    }
    if (!projectFilterId.isEmpty()) {
        const auto kParent=QLatin1StringView("parent");
        const auto filterValue=projects.value(projectFilterId);
        if (groupByProject && !filterValue.isObject()) return {};
        // Collect matching projects in hierarchy order: [filter, direct children in projectOrder].
        // A child group cannot have nested children, so skip scanning projectOrder for it.
        QStringList matchingOrder;
        if (filterValue.isObject() && filterValue[kParent].toString().isEmpty()) {
            for (const auto& pid : projectOrder) {
                if (pid!=projectFilterId && projects.value(pid)[kParent].toString()==projectFilterId) {
                    if (matchingOrder.isEmpty()) matchingOrder.append(projectFilterId);
                    matchingOrder.append(pid);
                }
            }
        }
        if (matchingOrder.isEmpty()) {
            QStringList result;
            for (const auto& id : source) {
                const auto it=entries.constFind(id);
                if (it!=entries.cend() && (*it)->config.value(kProject).toString()==projectFilterId)
                    result.append(id);
            }
            return result;
        }
        if (!groupByProject) {
            QSet<QString> matching(matchingOrder.cbegin(),matchingOrder.cend());
            QStringList result;
            for (const auto& id : source) {
                const auto it=entries.constFind(id);
                if (it!=entries.cend() && matching.contains((*it)->config.value(kProject).toString()))
                    result.append(id);
            }
            return result;
        }
        const qsizetype bucketCount=matchingOrder.size();
        QHash<QString,qsizetype> slotByProject;
        slotByProject.reserve(bucketCount);
        for (qsizetype i=0; i<bucketCount; ++i) slotByProject.insert(matchingOrder[i],i);
        QList<qsizetype> counts(bucketCount,0);
        QList<qsizetype> entrySlot(source.size(),-1);
        qsizetype total=0;
        for (qsizetype i=0; i<source.size(); ++i) {
            const auto entryIt=entries.constFind(source[i]);
            if (entryIt==entries.cend()) continue;
            const auto slotIt=slotByProject.constFind((*entryIt)->config.value(kProject).toString());
            if (slotIt!=slotByProject.cend()) {
                entrySlot[i]=*slotIt;
                ++counts[*slotIt];
                ++total;
            }
        }
        if (!total) return {};
        qsizetype cursor=0;
        for (qsizetype& c : counts) { const qsizetype n=c; c=cursor; cursor+=n; }
        QStringList result(total);
        for (qsizetype i=0; i<source.size(); ++i) {
            if (const qsizetype slot=entrySlot[i]; slot>=0) result[counts[slot]++]=source[i];
        }
        return result;
    }
    // Grouped all-project Overview / Home bundle order: projects in hierarchy order, Ungrouped last.
    if (projectOrder.isEmpty()) {
        QStringList result;
        result.reserve(source.size());
        for (const auto& id : source) {
            const auto it=entries.constFind(id);
            if (it!=entries.cend() && (*it)->config.value(kProject).toString().isEmpty())
                result.append(id);
        }
        return result;
    }
    const auto ordered=orderedProjects();
    const qsizetype projectCount=ordered.size();
    QHash<QString,qsizetype> slotByProject;
    slotByProject.reserve(projectCount);
    for (qsizetype i=0; i<projectCount; ++i) slotByProject.insert(ordered[i],i);
    QList<qsizetype> counts(projectCount+1,0);
    QList<qsizetype> entrySlot(source.size(),-1);
    qsizetype total=0;
    QString lastProject;
    qsizetype lastSlot=-1;
    for (qsizetype i=0; i<source.size(); ++i) {
        const auto entryIt=entries.constFind(source[i]);
        if (entryIt==entries.cend()) continue;
        const auto project=(*entryIt)->config.value(kProject).toString();
        qsizetype slot=-1;
        if (project.isEmpty()) slot=projectCount;
        else if (lastSlot>=0 && project==lastProject) slot=lastSlot;
        else if (const auto slotIt=slotByProject.constFind(project); slotIt!=slotByProject.cend()) {
            slot=*slotIt;
            lastProject=project;
            lastSlot=slot;
        }
        if (slot>=0) {
            entrySlot[i]=slot;
            ++counts[slot];
            ++total;
        }
    }
    if (!total) return {};
    qsizetype cursor=0;
    for (qsizetype& c : counts) { const qsizetype n=c; c=cursor; cursor+=n; }
    QStringList result(total);
    for (qsizetype i=0; i<source.size(); ++i) {
        if (const qsizetype slot=entrySlot[i]; slot>=0) result[counts[slot]++]=source[i];
    }
    return result;
}
void Service::reconcile() { reconcileViews({}); }
void Service::reconcileViews(const QString& stepFrom) {
    QScopedValueRollback<bool> reconcileGuard(reconciling,true);
    pruneIncoming();
    QElapsedTimer clock; clock.start(); qint64 previous=0; QJsonObject phases;
    auto phase=[&](const char* name) { const auto now=clock.nsecsElapsed(); phases[name]=(now-previous)/1e6; previous=now; };
    QStringList visible;
    const bool projectMode=layout=="projects" && inspectionId.isEmpty() && comparison.isEmpty() && window && !window->isolatesPreview();
    if (projectMode && window->isVisible() && !window->isMinimized()) visible=window->prepareProjects();
    if (window && window->isVisible() && !window->isMinimized() && !order.isEmpty()) {
        if (layout=="overview" && inspectionId.isEmpty() && comparison.isEmpty()) {}
        else if (window->isolatesPreview() && entries.contains(selected)) visible={selected};
        else if (!inspectionId.isEmpty() && entries.contains(inspectionId)) visible={inspectionId};
        else if (!comparison.isEmpty()) visible=comparison;
        else if (projectMode) {}
        else if (!stepFrom.isEmpty()) visible={selected};
        else if (layout=="gallery") { if(overviewOrder().contains(selected))visible={selected}; }
        else if (!selected.isEmpty()) { int i=std::max(0,int(order.indexOf(selected)));
            const int count=pageSize(); visible=order.mid((i/count)*count,count); }
    }
    phase("prepare_ms");
    QFrame* retained=nullptr;
    if (!stepFrom.isEmpty()) {
        const auto old=entries.value(stepFrom);
        const auto next=entries.value(selected);
        if (dynamic_cast<ImageView*>(old->view) && next->config.value("kind")=="image")
            retained=old->card;
        deactivate(stepFrom,retained!=nullptr);
    } else {
        for (const auto& id:order) if (!visible.contains(id)) deactivate(id);
    }
    phase("unload_ms");
    QElapsedTimer admission; admission.start(); int created=0; bool deferred=false;
    for (const auto& id:visible) {
        const auto entry=entries[id];
        if(!entry->active && created && (created>=2 || admission.elapsed()>=8)) { deferred=true; continue; }
        if (entry->active && entry->view) {
            const bool inspecting=inspectionId==id && entry->config.value("inspection").toObject()["enabled"].toBool();
            if ((entry->view->metrics()["backend"]=="vtk-gltf")!=inspecting) replaceInspectionView(id);
        }
        const bool fresh=!entry->active; activate(id,retained); created+=fresh;
    }
    if(deferred && !activationScheduled) {
        activationScheduled=true;
        QTimer::singleShot(1,this,[this] { activationScheduled=false; reconcile(); });
    }
    if (created && !comparison.isEmpty() && entries.value(selected) && comparisonGroup(entries[selected]->config)=="image") syncCamera(selected);
    phase("activate_ms");
    phases["reused_image_surface"]=retained!=nullptr;
    QStringList published; for(const auto& id:visible)if(entries[id]->active)published.append(id);
    if (window) {
        if (!retained) window->arrange(published,!stepFrom.isEmpty());
        phase("arrange_ms");
        if (const auto entry=entries.value(selected)) markViewedIfReady(*entry);
        window->navigation(!stepFrom.isEmpty()); phase("navigation_ms"); window->refreshInspection();
    }
    if (!window || !window->isVisible() || window->isMinimized()) {
        // Clear also cancels captures that finish after a later Show.
        ++thumbnailEpoch; cache.clear(false,"hidden");
    }
    else cache.trimForPressure();
    preloadReturnTarget();
    if(window)window->prepareThumbnails();
    watchers();
#if defined(__GLIBC__)
    if (releasedViews && visible.isEmpty()) {
        QElapsedTimer timer; timer.start(); const bool released=::malloc_trim(0)!=0;
        cache.observe("heap","trim",{},0,"views_released",timer.nsecsElapsed()/1000,{{"released",released}});
    }
#endif
    phase("watch_cache_trim_ms"); phases["total_ms"]=clock.nsecsElapsed()/1e6; runtimeTiming["reconcile"]=phases;
    releasedViews=false;
}
QJsonObject Service::navigate(int delta) {
    if (layout=="projects") return success();
    if (!inspectionId.isEmpty()) return success();
    if (!comparison.isEmpty()) return success();
    const auto navigationOrder=(layout=="overview" || layout=="single" || layout=="gallery")?overviewOrder():order;
    if (navigationOrder.isEmpty()) return success();
    const int raw=int(navigationOrder.indexOf(selected));
    int index=std::max(0,raw);
    if (layout=="grid" && !(window && window->isolatesPreview())) {
        const int page=index/pageSize();
        const int target=std::clamp(page+delta,0,int(navigationOrder.size()-1)/pageSize());
        if (target==page) return success();
        index=target*pageSize();
    } else if (raw<0) {
        index=delta>0?0:int(navigationOrder.size())-1;
    } else {
        const int target=std::clamp(index+delta,0,int(navigationOrder.size())-1);
        if (target==index) return success();
        index=target;
    }
    return request({{"method","select"},{"id",navigationOrder[index]}});
}

void PreviewWindow::setupMenus(QToolButton* openButton) {
    menuBar()->setNativeMenuBar(false);
    auto invoke=[this](QJsonObject command) {
        const auto result=service->request(command);
        if (!result["ok"].toBool()) reportError(result["error"].toString());
    };
    auto command=[this](QJsonObject request) {
        canvas->setFocus(Qt::OtherFocusReason);
        const auto result=service->request(request);
        activateWindow();
        if (!result["ok"].toBool()) reportError(result["error"].toString());
        const auto entry=service->entries.value(service->selected);
        if (entry && entry->surface) entry->surface->setFocus(Qt::OtherFocusReason);
    };
    auto action=[this](QMenu* menu,const QString& label,const QString& icon,const QKeySequence& shortcut,const std::function<void()>& run) {
        auto* item=menu->addAction(Chrome::desktop(icon),label); item->setShortcut(shortcut); item->setAutoRepeat(false);
        addAction(item); connect(item,&QAction::triggered,this,run); return item;
    };
    auto* file=menuBar()->addMenu("&File");
    action(file,"&Open Assets…","document-open",QKeySequence::Open,[openButton] { openButton->click(); });
    action(file,"Jump to…","edit-find",QKeySequence("Ctrl+K"),[this] { quickSwitch(); });
    action(file,"Compare &Files…","document-open",{},[this] {
        const auto before=QFileDialog::getOpenFileName(this,"Compare files: choose before",QDir::homePath(),"All files (*)");
        if(before.isEmpty()) return;
        const auto after=QFileDialog::getOpenFileName(this,"Compare files: choose after",QFileInfo(before).absolutePath(),"All files (*)");
        if(after.isEmpty()) return;
        const auto result=service->request({{"method","add"},{"entry",QJsonObject{{"kind","file"},{"path",after},{"before",before},
            {"label",QFileInfo(before).fileName()+" → "+QFileInfo(after).fileName()},{"settings",QJsonObject{{"file_mode","inline"}}}}}});
        if(!result["ok"].toBool()) { reportError(result["error"].toString()); return; }
        const auto opened=service->request({{"method","zoom"},{"id",result["id"]}});
        if(!opened["ok"].toBool()) reportError(opened["error"].toString());
    });
    file->addSeparator();
    addOriginalFileActions(file);
    file->addSeparator();
    saveAction=action(file,"Save &Screenshot","document-save",QKeySequence("Ctrl+Shift+S"),[this] { saveScreenshot(service->selected); });
    copyAction=action(file,"&Copy Image / Frame","edit-copy",QKeySequence("Ctrl+Shift+C"),[this] { saveScreenshot(service->selected,true); });
    action(file,"Copy View Screenshot","edit-copy",{},[this] {
        const auto entry=service->entries.value(service->selected);
        if (entry && entry->view) QGuiApplication::clipboard()->setImage(entry->view->snapshot());
    });
    action(file,"Annotate / Reference View…","edit-comment",QKeySequence("Ctrl+Shift+A"),[this] { reference(); });
    action(file,"Annotate / Reference Window…","edit-comment",{},[this] { reference(true); });
    action(file,"Save Window Screenshot","document-save-as",{},[this] { saveScreenshot(service->selected,false,true); });
    action(file,"Open Screenshot Folder","folder-pictures",{},[this] {
        const auto directory=captureDirectory();
        if (!QDir().mkpath(directory)) { reportError("Cannot create screenshot folder: "+directory); return; }
        if (!QDesktopServices::openUrl(QUrl::fromLocalFile(directory))) reportError("Cannot open screenshot folder: "+directory);
    });
    file->addSeparator();
    closeAction=action(file,"&Close Preview","window-close",QKeySequence::Close,[this,command] { command({{"method","remove"},{"id",service->selected}}); });
    closeSelectedAction=action(file,"Close &Selected Previews","window-close",{},[this] { closeMarked(); });
    reopenAction=action(file,"&Undo Close","edit-undo",QKeySequence("Ctrl+Shift+T"),[command] { command({{"method","reopen"}}); });
    auto* closeAllAction=action(file,"Close &All Previews","window-close",{},[command] { command({{"method","close_all"}}); });
    connect(file,&QMenu::aboutToShow,this,[this,closeAllAction] { closeAllAction->setEnabled(!service->order.isEmpty()); });
    file->addSeparator();
    action(file,"&Quit","application-exit",QKeySequence::Quit,[invoke] { invoke({{"method","quit"}}); });

    auto* view=menuBar()->addMenu("&View");
    auto* explorerAction=action(view,"Folder Explorer","sidebar-show",QKeySequence("Ctrl+B"),[this] { explorerToggle->click(); });
    explorerAction->setCheckable(true);
    connect(explorerToggle,&QToolButton::toggled,explorerAction,&QAction::setChecked);
    action(view,"Project Previews","view-grid",QKeySequence("Ctrl+9"),[invoke] { invoke({{"method","layout"},{"layout","projects"}}); });
    action(view,"Image Gallery","view-preview",QKeySequence("Ctrl+8"),[invoke] { invoke({{"method","layout"},{"layout","gallery"}}); });
    action(view,"Incoming Previews","notifications",{},[this] { openAllIncoming(); });
    action(view,"All Open Previews","view-grid",QKeySequence("Ctrl+0"),[invoke] { invoke({{"method","layout"},{"layout","overview"}}); });
    action(view,"Clear Image and Thumbnail Cache","edit-clear",{},[invoke] { invoke({{"method","cache"},{"action","clear"}}); });
    action(view,"Agent Sidebar","utilities-terminal",QKeySequence("Ctrl+Shift+K"),[this] {
        if (codexDock && codexDock->isVisible()) collapseCodex(); else openCodex();
    });
    fullscreenAction=action(view,"&Full Screen","view-fullscreen",QKeySequence("F11"),[this] { toggleFullscreen(); });
    fullscreenAction->setCheckable(true);
    view->addSeparator();
    inspectAction=action(view,"Inspect &3D","edit-find",{},[this,invoke] {
        invoke({{"method","inspect"},{"id",service->selected},{"action",service->inspectionId==service->selected?"close":"open"}});
    });
    fitAction=action(view,"&Fit View","zoom-fit-best",QKeySequence("F"),[this] {
        const auto entry=service->entries.value(service->selected); if (entry && entry->view) entry->view->fit();
    });
    modelActions.append(action(view,"&Reset Camera","view-refresh",QKeySequence("Ctrl+Home"),[this] {
        const auto entry=service->entries.value(service->selected); if (entry && entry->view) entry->view->resetView();
    }));
    auto* camera=view->addMenu("Camera &Views");
    const QStringList names{"Front","Back","Right","Left","Top","Bottom","Isometric"};
    const QStringList values{"front","back","right","left","top","bottom","isometric"};
    const QStringList keys{"1","Ctrl+1","3","Ctrl+3","7","Ctrl+7","9"};
    for (int i=0;i<names.size();++i) {
        auto* item=action(camera,names[i],"",QKeySequence(keys[i]),[this,invoke,value=values[i]] { invoke({{"method","camera_view"},{"id",service->selected},{"view",value}}); });
        const int digit=keys[i].right(1).toInt(); const bool ctrl=keys[i].startsWith("Ctrl");
        item->setShortcuts({QKeySequence(keys[i]),QKeySequence(int(Qt::KeypadModifier)|(ctrl?int(Qt::ControlModifier):0)|int(Qt::Key_0+digit))});
        modelActions.append(item);
    }
    auto* current=view->addMenu("Preview &Options");
    connect(current,&QMenu::aboutToShow,this,[this,current] { current->clear(); populatePreviewMenu(current,service->selected,false); });
    view->addSeparator();
    auto* layoutMenu=view->addMenu("&Layout");
    auto* layoutGroup=new QActionGroup(layoutMenu); layoutGroup->setExclusive(true);
    for (int i=0;i<7;++i) {
        auto* item=layoutMenu->addAction(i==6?"Image Gallery":i==5?"Project Previews":i==4?"All Open Previews":i==0?"Single Preview":QString("%1 × %1 Grid").arg(i+1));
        item->setCheckable(true); item->setData(i); layoutGroup->addAction(item);
        connect(item,&QAction::triggered,this,[invoke,i] {
            QJsonObject patch{{"method","layout"},{"layout",i==6?"gallery":i==5?"projects":i==4?"overview":i==0?"single":"grid"}};
            if (i>0 && i<4) patch["grid_size"]=i+1;
            invoke(patch);
        });
    }
    connect(layoutMenu,&QMenu::aboutToShow,this,[this,layoutGroup] {
        const int index=service->layout=="gallery"?6:service->layout=="projects"?5:service->layout=="overview"?4:service->layout=="single"?0:service->gridSize-1;
        for (auto* item:layoutGroup->actions()) item->setChecked(service->comparison.isEmpty() && item->data().toInt()==index);
    });
    connect(view,&QMenu::aboutToShow,this,[this,current] { current->setEnabled(!service->selected.isEmpty()); });
    auto* compare=action(view,"&Compare With…","",{},[this] { compareWith(); });
    connect(view,&QMenu::aboutToShow,this,[this,compare] {
        const auto source=service->entries.value(service->selected);
        compare->setEnabled(source && !comparisonGroup(source->config).isEmpty());
    });
    auto* sync=view->addAction("&Sync Comparison Cameras"); sync->setCheckable(true);
    connect(sync,&QAction::triggered,this,[invoke](bool enabled) { invoke({{"method","compare"},{"camera_sync",enabled}}); });
    auto* end=action(view,"&End Comparison","",{},[invoke] { invoke({{"method","compare"},{"ids",QJsonArray{}}}); });
    connect(view,&QMenu::aboutToShow,this,[this,sync,end] {
        const auto source=service->entries.value(service->selected);
        sync->setText(source && source->config["kind"]=="image"?"&Sync Comparison Pan / Zoom":"&Sync Comparison Cameras");
        sync->setEnabled(!service->comparison.isEmpty()); sync->setChecked(service->cameraSync); end->setEnabled(!service->comparison.isEmpty());
    });

    auto* go=menuBar()->addMenu("&Go");
    auto* previousAction=go->addAction(Chrome::desktop("go-previous"),"&Previous\tLeft");
    auto* nextAction=go->addAction(Chrome::desktop("go-next"),"&Next\tRight");
    connect(previousAction,&QAction::triggered,previous,&QToolButton::click); connect(nextAction,&QAction::triggered,next,&QToolButton::click);
    connect(go,&QMenu::aboutToShow,this,[this,previousAction,nextAction] { previousAction->setEnabled(previous->isEnabled()); nextAction->setEnabled(next->isEnabled()); });
    auto* reloadAction=action(go,"&Reload / Rebuild","view-refresh",QKeySequence("Ctrl+R"),[this,invoke] { if (!service->selected.isEmpty()) invoke({{"method","reload"},{"id",service->selected}}); });
    connect(go,&QMenu::aboutToShow,this,[this,reloadAction] { reloadAction->setEnabled(!service->selected.isEmpty()); });

    auto* settings=menuBar()->addMenu("&Settings");
    connect(settings,&QMenu::aboutToShow,this,[this,settings] {
        qDeleteAll(settings->findChildren<QMenu*>(QString(),Qt::FindDirectChildrenOnly));
        settings->clear();
        auto* themes=settings->addMenu("&Theme");
        auto* choices=new QActionGroup(themes);
        for (const auto& mode:QStringList{"auto","dark","light"}) {
            auto label=mode; label[0]=label[0].toUpper();
            auto* choice=themes->addAction(label);
            choice->setData(mode); choice->setCheckable(true); choice->setChecked(service->theme==mode);
            choices->addAction(choice);
            connect(choice,&QAction::triggered,this,[this,choices,mode] {
                const auto result=service->request({{"method","theme"},{"mode",mode}});
                if (!result["ok"].toBool()) {
                    for (auto* item:choices->actions()) item->setChecked(item->data().toString()==service->theme);
                    reportError(result["error"].toString());
                }
            });
        }
        auto* closing=settings->addMenu("After &Closing a Preview");
        auto* destinations=new QActionGroup(closing);
        destinations->setExclusive(true);
        for (const auto& mode:QStringList{"left","last"}) {
            auto* choice=closing->addAction(mode=="left"?"&Left Preview":"&Last Viewed Preview");
            choice->setData(mode); choice->setCheckable(true); choice->setChecked(service->closeBehavior==mode);
            destinations->addAction(choice);
            connect(choice,&QAction::triggered,this,[this,destinations,mode] {
                const auto result=service->request({{"method","close_behavior"},{"mode",mode}});
                if (!result["ok"].toBool()) {
                    for (auto* item:destinations->actions()) item->setChecked(item->data().toString()==service->closeBehavior);
                    reportError(result["error"].toString());
                }
            });
        }
        settings->addSeparator();
        auto* protect=settings->addAction("Keep my view when a&gents send previews");
        protect->setCheckable(true); protect->setChecked(service->protectView);
        connect(protect,&QAction::triggered,this,[this,protect](bool enabled) {
            QSettings prefs(service->statePath+"/window.ini",QSettings::IniFormat);
            prefs.setValue("protect_agent_view",enabled); prefs.sync();
            if(prefs.status()!=QSettings::NoError) { protect->setChecked(service->protectView); reportError("Could not save the agent view preference"); return; }
            service->protectView=enabled;
        });
        settings->addSection("Defaults for New Previews");
        for (const auto& group:QStringList{"image","video","audio","3d"}) {
            auto* defaults=settings->addMenu(group=="3d"?"&3D / Materials":group=="image"?"&Images":group=="audio"?"&Audio / Music":"&Videos");
            populateSettings(defaults,group=="3d"?"material":group,service->preferences.value(group).toObject(),[this,group](QJsonObject patch) {
                const auto result=service->request({{"method","defaults"},{"group",group},{"settings",patch}});
                if (!result["ok"].toBool()) reportError(result["error"].toString());
            },true);
        }
    });
    auto* help=menuBar()->addMenu("&Help");
    action(help,"&Keyboard Shortcuts","help-contents",QKeySequence::HelpContents,[this] {
        QMessageBox::information(this,"Keyboard Shortcuts","Point at a preview to target its shortcuts and menus.\nOutside previews, the last active preview stays the target.\n\nCtrl+O   Open files      Ctrl+B   Browse folders\nCtrl+K   Jump to a project or preview\nCtrl+0   Overview      Ctrl+8   Gallery\nF10   Application menu      Ctrl+M   Toggle menu bar\nSelect previews: checkbox / Ctrl+click\nSelect range: Shift+click · Add range: Ctrl+Shift+click\nClose checked previews: Close selected in toolbar / File menu\nOverview: Ctrl+F search · Enter opens first match · Esc clears search\nOverview: Ctrl+Space toggles selection\nClose preview: Ctrl+W\nUndo close (previews / notifications): Ctrl+Shift+T\nPrevious / next: Left / Right\nFull screen: F11 · Exit: Esc or F11\nVideo full screen: double click\nFit image / 3D / graph: F\nFiles: Alt+Z soft wrap · Ctrl+F find\nReset camera: Ctrl+Home\nEdges: E · Triangle count: M (3D)\nPerspective / orthographic: 5 or Numpad 5\n4 View: Ctrl+Alt+Q (3D Preview)\nCamera: 1 front · 3 right · 7 top · 9 isometric\nCtrl+1 / 3 / 7: opposite view · Numpad supported\nSave screenshot: Ctrl+Shift+S\nCopy screenshot: Ctrl+Shift+C\nReload / rebuild: Ctrl+R\nAudio/video: Space pause · M mute · Home restart\nAudio/video seek: Shift+Left / Right\n3D animation: Space pause · Home restart · Shift+Left / Right seek");
    });
    action(help,"&About Asset Preview","help-about",{},[this] { QMessageBox::about(this,"About Asset Preview","Asset Preview\nLive images, audio, models, videos and baked materials.\nMIT licensed. Dependencies retain their own licenses."); });
}

PreviewWindow::PreviewWindow(Service* s) : service(s) {
    if(QGuiApplication::platformName()=="wayland" || QGuiApplication::platformName()=="xcb") {
        // Establish the compositing surface before the window is shown. Qt
        // otherwise recreates its native window when the first image is added.
        auto* composition=new QOpenGLWidget(this);
        composition->setObjectName("imageComposition");
        composition->hide();
    }
    thumbnailInputQuiet.setSingleShot(true);
    connect(&thumbnailInputQuiet,&QTimer::timeout,this,&PreviewWindow::scheduleThumbnailPreparation);
    hoverPosition=QCursor::pos();
    setWindowTitle("Asset Preview"); setWindowIcon(QIcon(QStringLiteral(":/icon.svg")));
    setMinimumSize(540,380); resize(1180,780); setAcceptDrops(true);
    workspace=new QWidget;
    auto* split=new QHBoxLayout(workspace); split->setContentsMargins(0,0,0,0); split->setSpacing(0);
    library=new Library::Rail(workspace);
    auto* central=new QWidget(workspace);
    split->addWidget(library); split->addWidget(central,1);
    auto* vertical=new QVBoxLayout(central); vertical->setContentsMargins(0,0,0,0); vertical->setSpacing(0);
    previewBody=central;
    auto* addButton=new QToolButton; addButton->setObjectName("openFiles"); addButton->setText("Open"); addButton->setMinimumHeight(28);
    addButton->setIcon(Chrome::icon(Chrome::Symbol::Open));
    addButton->setToolButtonStyle(Qt::ToolButtonTextBesideIcon); addButton->setAutoRaise(true);
    closeAllButton=new QToolButton; closeAllButton->setText("Close All"); closeAllButton->setMinimumHeight(25); closeAllButton->setAutoRaise(true);
    closeAllButton->setObjectName("closeAll"); closeAllButton->setToolTip("Close all previews and stop their generators; keep files and remembered settings");
    auto* controls=new QHBoxLayout; controls->setSpacing(4);
    brand=new QToolButton;
    brand->setObjectName("libraryHome"); brand->setText(" Asset Preview");
    brand->setAccessibleName("Asset Preview library");
    brand->setToolTip("Back to library (Esc)");
    brand->setCursor(Qt::PointingHandCursor);
    brand->setIcon(windowIcon()); brand->setIconSize({26,26});
    brand->setFont(Library::type(font(),16,QFont::Bold)); brand->setFocusPolicy(Qt::StrongFocus);
    auto* separator=new QFrame; separator->setObjectName("hairline"); separator->setFixedSize(1,23);
    controls->addWidget(brand); controls->addWidget(separator);
    connect(brand,&QToolButton::clicked,this,[this] {
        overviewSearchReturn.reset(); overviewSearch->clear();
        const auto result=service->request({{"method","layout"},{"layout","overview"},{"project_filter",""},
            {"group_projects",true},{"overview_unviewed_only",false},{"overview_incoming_only",false}});
        if(!result["ok"].toBool())reportError(result["error"].toString());
    });
    explorerToggle=new QToolButton; explorerToggle->setObjectName("explorerToggle");
    explorerToggle->setFixedSize(30,30); explorerToggle->setAutoRaise(true); explorerToggle->setCheckable(true);
    explorerToggle->setIcon(Chrome::icon(Chrome::Symbol::Sidebar));
    explorerToggle->setAccessibleName("Toggle folder explorer");
    explorerToggle->setToolTip("Show / hide folder explorer (Ctrl+B)");
    previous=new QToolButton; next=new QToolButton; previous->setObjectName("previousPreview"); next->setObjectName("nextPreview"); previous->setFixedSize(30,30); next->setFixedSize(30,30);
    previous->setIcon(Chrome::icon(Chrome::Symbol::Back));
    next->setIcon(Chrome::icon(Chrome::Symbol::Forward));
    previous->setAutoRaise(true); next->setAutoRaise(true);
    previous->setAccessibleName("Previous preview or page"); next->setAccessibleName("Next preview or page");
    previous->setToolTip("Previous preview / page (Left)"); next->setToolTip("Next preview / page (Right)");
    selection=new PreviewComboBox; selection->setObjectName("previewSelection"); selection->setPlaceholderText("No preview selected"); selection->setAccessibleName("Selected preview"); selection->setMinimumHeight(25); selection->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Fixed);
    selection->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon); selection->setMinimumContentsLength(30); selection->setMinimumWidth(62); selection->setMaximumWidth(320);
    density=new PreviewComboBox; density->setObjectName("layoutPicker"); density->addItems({"Single","2×2","3×3","4×4","Overview","Projects","Gallery"}); density->setMinimumHeight(25);
    density->setAccessibleName("Preview layout");
    density->setMinimumWidth(38);
    density->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);
    density->setToolTip("All layouts");

    inspectionMode=new PreviewComboBox; inspectionMode->setObjectName("inspectionMode");
    inspectionMode->addItem("Preview","preview"); inspectionMode->addItem("Part mode","parts"); inspectionMode->addItem("Cut mode","cuts");
    inspectionMode->setMinimumHeight(25); inspectionMode->setAccessibleName("3D preview mode");
    inspectionMode->setToolTip("Switch between the ordinary preview, component selection and planar cuts (GLB/glTF)");
    connect(inspectionMode,&QComboBox::activated,this,&PreviewWindow::switchInspectionMode);
    syncButton=new Chrome::Filter("Sync camera"); syncButton->setToolTip("Link orbit, pan and zoom in both comparison views"); syncButton->hide();
    position=new QLabel; position->setObjectName("previewCount"); position->setAlignment(Qt::AlignCenter);
    controls->addWidget(explorerToggle);
    controls->addWidget(previous);
    controls->addWidget(next);
    controls->addWidget(selection);
    position->setFixedWidth(position->fontMetrics().horizontalAdvance("0000 / 0000"));
    controls->addWidget(position);
    auto* jump=new QToolButton;
    jump->setObjectName("jumpTo");
    jump->setCursor(Qt::PointingHandCursor); jump->setFocusPolicy(Qt::StrongFocus);
    jump->setIcon(Chrome::icon(Chrome::Symbol::Search)); jump->setIconSize({19,19});
    jump->setToolTip("Jump to a project or preview (Ctrl+K)"); jump->setAccessibleName("Jump to project or preview");
    controls->addWidget(jump);
    connect(jump,&QToolButton::clicked,this,&PreviewWindow::quickSwitch);
    connect(library->jump,&QToolButton::clicked,this,&PreviewWindow::quickSwitch);
    overviewSearch=new QLineEdit;
    controls->addWidget(overviewSearch,3);
    controls->addStretch(1);
    controls->addWidget(inspectionMode); controls->addWidget(syncButton);
    controls->addWidget(closeAllButton);
    modeSwitch=new QFrame;
    modeSwitch->setObjectName("modeSwitch");
    auto* modes=new QHBoxLayout(modeSwitch); modes->setContentsMargins(2,2,2,2); modes->setSpacing(1);
    auto mode=[&](Chrome::Symbol symbol,const QString& label,int index) {
        auto* button=new QToolButton(modeSwitch);
        button->setIcon(Chrome::icon(symbol)); button->setIconSize({18,18}); button->setFixedSize(32,26);
        button->setCheckable(true); button->setProperty("index",index);
        button->setCursor(Qt::PointingHandCursor); button->setFocusPolicy(Qt::StrongFocus);
        button->setAccessibleName(label); button->setToolTip(label);
        connect(button,&QToolButton::clicked,this,[this,index] { density->activated(index); });
        layouts.append(button); modes->addWidget(button);
    };
    mode(Chrome::Symbol::Grid,"Overview (Ctrl+0)",4);
    mode(Chrome::Symbol::Gallery,"Gallery (Ctrl+8)",6);
    mode(Chrome::Symbol::Single,"Single preview",0);
    mode(Chrome::Symbol::Folder,"Project previews (Ctrl+9)",5);
    modes->addWidget(density);
    controls->addWidget(modeSwitch);
    auto* rule=new QFrame; rule->setObjectName("hairline"); rule->setFixedSize(1,22);
    controls->addSpacing(3); controls->addWidget(rule); controls->addSpacing(3);
    auto* codexButton=new QToolButton; codexButton->setText("Agent"); codexButton->setObjectName("codexToggle"); codexButton->setAutoRaise(true);
    codexButton->setCheckable(true);
    codexButton->setToolTip("Open / collapse the originating agent conversation (Ctrl+Shift+K)");
    connect(codexButton,&QToolButton::clicked,this,[this] { if(codexDock && codexDock->isVisible()) collapseCodex(); else openCodex(); });
    auto* referenceButton=new QToolButton; referenceButton->setText("Reference"); referenceButton->setObjectName("referenceView"); referenceButton->setAutoRaise(true);
    referenceButton->setToolTip("Capture what you are looking at, annotate it and attach it to the agent draft (Ctrl+Shift+A)");
    connect(referenceButton,&QToolButton::clicked,this,[this] { reference(); });
    referenceButton->setIcon(Chrome::icon(Chrome::Symbol::Reference));
    codexButton->setIcon(Chrome::icon(Chrome::Symbol::Agent));
    addButton->setToolTip("Open assets (Ctrl+O)");
    for(auto* button:{referenceButton,codexButton,previous,next,explorerToggle,addButton,closeAllButton}) {
        button->setAccessibleName(button->accessibleName().isEmpty()?button->text():button->accessibleName());
        button->setCursor(Qt::PointingHandCursor);
        button->setFocusPolicy(Qt::StrongFocus);
        button->setMinimumHeight(30);
        button->setIconSize({18,18});
    }
    selection->setMinimumHeight(30); inspectionMode->setMinimumHeight(30);
    selection->setFont(Library::type(font(),14,QFont::DemiBold));
    selection->setMinimumWidth(48);
    setupIncomingButton();
    controls->addWidget(incomingButton); controls->addWidget(referenceButton); controls->addWidget(codexButton);
    controls->addWidget(addButton);
    menuButton=new QToolButton; menuButton->setCursor(Qt::PointingHandCursor);
    menuButton->setObjectName("applicationMenu"); menuButton->setAccessibleName("Application menu");
    menuButton->setFocusPolicy(Qt::StrongFocus); menuButton->setToolTip("Application menu (F10)");
    menuButton->setIcon(Chrome::icon(Chrome::Symbol::Menu)); menuButton->setIconSize({20,20});
    controls->addWidget(menuButton);
    auto* toolbar=new QToolBar("Preview Toolbar",this); toolbar->setObjectName("previewToolbar"); toolbar->setMovable(false);
    auto* toolbarControls=new QWidget; toolbarControls->setLayout(controls); controls->setContentsMargins(10,6,10,6);
    toolbarControls->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed); toolbar->addWidget(toolbarControls); addToolBar(toolbar);
    canvas=new QWidget; canvas->setFocusPolicy(Qt::StrongFocus);
    grid=new QGridLayout(canvas); grid->setContentsMargins(0,0,0,0); grid->setSpacing(6);
    projectTools=new QWidget(central); auto* projectBar=new QHBoxLayout(projectTools);
    projectBar->setContentsMargins(16,7,14,2); projectBar->setSpacing(6);
    libraryTitle=new QLabel; libraryTitle->setFont(Library::type(font(),21,QFont::Bold));
    libraryTitle->setTextFormat(Qt::PlainText); libraryTitle->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Preferred);
    libraryTitle->setMinimumWidth(0);
    libraryCount=new QLabel; libraryCount->setObjectName("previewCount");
    libraryCount->setFont(Library::type(font(),13,QFont::Medium));
    groupProjects=new Chrome::Filter("Group",projectTools); groupProjects->setObjectName("groupProjects");
    groupProjects->setAccessibleName("Group by project"); groupProjects->setToolTip("Group previews by project");
    unviewedOnly=new Chrome::Filter("New",projectTools); unviewedOnly->setObjectName("unviewedOnly");
    unviewedOnly->setToolTip("Show only items you haven’t opened in Single (exclusive with Incoming only)");
    incomingOnly=new Chrome::Filter("Incoming",projectTools); incomingOnly->setObjectName("incomingOnly");
    incomingOnly->setToolTip("Show only incoming previews from agents in order (exclusive with New only)");
    dismissIncoming=new QToolButton(projectTools); dismissIncoming->setObjectName("dismissIncoming");
    dismissIncoming->setCursor(Qt::PointingHandCursor); dismissIncoming->setText("Dismiss all"); dismissIncoming->setAutoRaise(true);
    dismissIncoming->setToolTip("Dismiss all incoming preview notifications; keep files");
    projectFilter=new PreviewComboBox(projectTools); projectFilter->setObjectName("projectFilter"); projectFilter->setAccessibleName("Filter by project");
    projectFilter->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon); projectFilter->setMinimumContentsLength(17);
    projectFilter->setMinimumWidth(85); projectFilter->setMaximumWidth(220);
    projectDensity=new PreviewComboBox(projectTools); projectDensity->setObjectName("projectDensity"); projectDensity->setAccessibleName("Project grid size");
    projectDensity->addItems({"Auto","2 × 2","3 × 3","4 × 4"});
    projectDensity->setToolTip("Project grid size");
    projectDensity->setFixedWidth(qMax(106,projectDensity->fontMetrics().horizontalAdvance("4 × 4")+58));
    projectBar->addWidget(libraryTitle);
    projectBar->addWidget(libraryCount);
    projectBar->addStretch(0);
    projectBar->addWidget(projectFilter,2);
    projectBar->addStretch(1);
    projectBar->addWidget(unviewedOnly); projectBar->addWidget(incomingOnly);
    projectBar->addWidget(dismissIncoming); projectBar->addWidget(projectDensity);
    projectBar->addWidget(groupProjects);
    sizeControls=new QWidget;
    auto* zoom=new QHBoxLayout(sizeControls); zoom->setSpacing(0); zoom->setContentsMargins(0,0,0,0);
    thumbnailSize=new Library::SizeSlider;
    thumbnailSize->setRange(0,8); thumbnailSize->setPageStep(1);
    thumbnailSize->setAccessibleName("Thumbnail size"); thumbnailSize->setToolTip("Thumbnail size");
    thumbnailSize->setFixedWidth(94); thumbnailSize->setCursor(Qt::PointingHandCursor);
    auto zoomStep=[&](int direction) {
        auto* button=new QToolButton(sizeControls);
        button->setAccessibleName(direction<0?"Smaller thumbnails":"Larger thumbnails");
        button->setToolTip(button->accessibleName()); button->setCursor(Qt::PointingHandCursor);
        button->setIcon(Chrome::icon(direction<0?Chrome::Symbol::Small:Chrome::Symbol::Large));
        button->setFixedSize(32,34); button->setFocusPolicy(Qt::StrongFocus);
        connect(button,&QToolButton::clicked,this,[this,direction] {
            thumbnailSize->setValue(thumbnailSize->value()+direction);
        });
        zoom->addWidget(button);
    };
    zoomStep(-1); zoom->addWidget(thumbnailSize); zoomStep(1);
    projectBar->addWidget(sizeControls);
    workspace->installEventFilter(this);
    vertical->addWidget(projectTools);
    auto updateProjectLayout=[this](QJsonObject request) {
        request["method"]="layout"; const auto result=service->request(request);
        if (!result["ok"].toBool()) { reportError(result["error"].toString()); navigation(); }
    };
    connect(groupProjects,&QCheckBox::toggled,this,[updateProjectLayout](bool enabled) { updateProjectLayout({{"group_projects",enabled}}); });
    connect(unviewedOnly,&QCheckBox::toggled,this,[updateProjectLayout](bool enabled) { updateProjectLayout({{"overview_unviewed_only",enabled}}); });
    connect(incomingOnly,&QCheckBox::toggled,this,[updateProjectLayout](bool enabled) { updateProjectLayout({{"overview_incoming_only",enabled}}); });
    connect(dismissIncoming,&QToolButton::clicked,this,[this] { dismissAllIncoming(); });
    connect(projectFilter,&QComboBox::activated,this,[this,updateProjectLayout](int i) { updateProjectLayout({{"project_filter",projectFilter->itemData(i).toString()}}); });
    connect(projectDensity,&QComboBox::activated,this,[updateProjectLayout](int i) { updateProjectLayout({{"project_grid_size",i==0?0:i+1}}); });
    auto chooseProject=[this,updateProjectLayout](const QString& id) {
        overviewSearch->clear();
        updateProjectLayout({{"project_filter",id},{"overview_unviewed_only",false},{"overview_incoming_only",false}});
    };
    library->choose=chooseProject; library->organize=[this](const QString& id,const QPoint& p){ organizeProject(id,p); };
    connect(library->all,&QToolButton::clicked,this,[chooseProject]{ chooseProject({}); });
    connect(library->folders,&QToolButton::clicked,explorerToggle,&QToolButton::click);
    connect(library->unseen,&QToolButton::clicked,unviewedOnly,&QCheckBox::click);
    connect(library->inbox,&QToolButton::clicked,incomingOnly,&QCheckBox::click);
    projectGrid=new ProjectGrid(canvas); projectGrid->hide();
    projectGrid->viewportChanged=[this] { service->reconcile(); };
    projectGrid->chosen=[this](const QString& project,const QString& current) {
        if (project.isEmpty()) { service->request({{"method","zoom"},{"id",current}}); return; }
        const auto result=service->request({{"method","project"},{"id",project},{"current",current}});
        if (!result["ok"].toBool()) reportError(result["error"].toString());
    };
    gallerySplitter=new QSplitter(Qt::Horizontal,canvas); gallerySplitter->setObjectName("gallerySplitter");
    gallerySplitter->setChildrenCollapsible(false); gallerySplitter->setHandleWidth(1); gallerySplitter->hide();
    galleryShelf=new QWidget(gallerySplitter);
    auto* galleryColumn=new QVBoxLayout(galleryShelf);
    galleryColumn->setContentsMargins(0,0,0,0); galleryColumn->setSpacing(0);
    galleryShelf->setMinimumWidth(176);
    galleryBody=new QWidget(gallerySplitter); galleryBody->setMinimumWidth(240);
    galleryLayout=new QVBoxLayout(galleryBody); galleryLayout->setContentsMargins(0,0,0,0);
    overview=new OverviewGrid(&service->cache,service->thumbnailDirectory,canvas); overview->hide();
    connect(overview->emptyAction,&QToolButton::clicked,this,[this,addButton,updateProjectLayout] {
        if(overview->searching()) {
            overviewSearch->clear();
            overviewSearch->setFocus(Qt::OtherFocusReason);
        } else if(service->overviewIncomingOnly || service->overviewUnviewedOnly) {
            updateProjectLayout({{"overview_incoming_only",false},{"overview_unviewed_only",false}});
        } else addButton->click();
    });
    connect(thumbnailSize,&QSlider::valueChanged,this,[this](int step) {
        overview->setThumbnailStep(step);
        QSettings prefs(service->statePath+"/window.ini",QSettings::IniFormat);
        prefs.setValue("thumbnail_step",step);
    });
    overviewSearch->setObjectName("overviewSearch");
    overviewSearch->setAccessibleName("Search previews");
    overviewSearch->setPlaceholderText("Search previews");
    overviewSearch->setFont(Library::type(font(),14));
    overviewSearch->setToolTip("Search by name, ID, path, type, project or group (Ctrl+F)");
    overviewSearch->addAction(Chrome::icon(Chrome::Symbol::Search),QLineEdit::LeadingPosition)->setEnabled(false);
    Library::clearAction(overviewSearch);
    overviewSearch->setMinimumHeight(25);
    overviewSearch->setMaximumWidth(385); overviewSearch->setMinimumWidth(80);
    overviewSearch->installEventFilter(this);

    overviewSearch->hide();
    findOverview=new QShortcut(QKeySequence::Find,this);
    findOverview->setEnabled(false);
    connect(findOverview,&QShortcut::activated,this,[this] {
        overviewSearch->setFocus(Qt::ShortcutFocusReason);
        overviewSearch->selectAll();
    });
    connect(overviewSearch,&QLineEdit::textChanged,this,[this](const QString& text) {
        overview->setSearchText(text,service->selected);
        updateOverviewCount();
        if (overview->viewportChanged) overview->viewportChanged();
    });
    connect(overviewSearch,&QLineEdit::returnPressed,this,[this] {
        if (overview->searching() && overview->itemCount()) overview->activated(overview->firstId());
    });
    overview->keyFor=[this](const QString& id) {
        if (auto model=inlineModels.find(id);model!=inlineModels.end())
            return model->key=service->thumbnailKey(*model->entry);
        const auto e=service->entries.value(id);
        return e?service->thumbnailKey(*e):QString();
    };
    overview->configFor=[this](const QString& id) {
        QJsonObject config;
        if (const auto entry=thumbnailEntry(id))
            for (const auto* name:{"path","kind","settings","camera","maps","sample_model","selection_thumbnail"})
                if (entry->config.contains(name)) config[name]=entry->config[name];
        return config;
    };
    overview->thumbnailChanged=[this](const QString& id) {
        if (auto model=inlineModels.find(id);model!=inlineModels.end()) {
            const auto image=service->cache.peekThumbnail(model->key);
            for (const auto& entry:service->entries)
                if (entry->view && entry->config["kind"]=="selection")
                    static_cast<SelectionView*>(entry->view)->setModelThumbnail(id,image);
        } else if(comparisonGrid)comparisonGrid->refresh();
    };
    overview->activated=[this](const QString& id) {
        markAnchor=id;
        if (overviewSearch->isVisible() && overview->searching())
            overviewSearchReturn=OverviewSearchReturn{id,service->projectFilterId,service->groupByProject,
                service->overviewUnviewedOnly,service->overviewIncomingOnly,overviewSearch->hasFocus(),overview->verticalScrollBar()->value()};
        const auto result=service->request({{"method",service->layout=="gallery"?"select":"zoom"},{"id",id}});
        if (!result["ok"].toBool()) {
            overviewSearchReturn.reset();
            reportError(result["error"].toString());
        }
        else if (service->layout!="gallery") if (const auto e=service->entries.value(id);e && e->surface) e->surface->setFocus(Qt::OtherFocusReason);
    };
    overview->selected=[this](const QString& id) { selectCard(id); };
    overview->galleryRequested=[updateProjectLayout](const QString& project) {
        updateProjectLayout({{"layout","gallery"},{"project_filter",project.isEmpty()?QString("@ungrouped"):project}});
    };
    overview->closeGroupRequested=[this](const QString& project) {
        QJsonArray ids;
        for(const auto& id:service->order)
            if(service->matchesProject(service->entries.value(id)->config.value("project").toString(),project.isEmpty()?QString("@ungrouped"):project))ids.append(id);
        if(ids.isEmpty())return;
        const auto result=service->request({{"method","remove_many"},{"ids",ids}});
        if(!result["ok"].toBool())reportError(result["error"].toString());
    };
    overview->marked=[this](const QString& id,Qt::KeyboardModifiers modifiers) { markCard(id,modifiers); };
    overview->organizeRequested=[this](const QString& id,const QPoint& position) { organizeProject(id,position); };
    overview->fileMenuRequested=[this](const QString& id,const QPoint& position) { showOriginalFileMenu(id,position); };
    overview->viewportChanged=[this] {
        if(thumbnailWatchScheduled)return;
        thumbnailWatchScheduled=true;
        QTimer::singleShot(0,this,[this] { thumbnailWatchScheduled=false; service->watchers(); });
    };
    vertical->addWidget(canvas,1);
    explorerSplitter=new QSplitter(Qt::Horizontal,this); explorerSplitter->setObjectName("explorerSplitter");
    explorerSplitter->setChildrenCollapsible(false); explorerSplitter->setHandleWidth(5);
    explorer=new QTreeWidget(explorerSplitter); explorer->setObjectName("folderExplorer");
    explorer->setAccessibleName("Preview categories and files"); explorer->setHeaderHidden(true);
    explorer->setMinimumWidth(170); explorer->setUniformRowHeights(true); explorer->setIndentation(18);
    explorer->setTextElideMode(Qt::ElideMiddle); explorer->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    explorer->setEditTriggers(QAbstractItemView::NoEditTriggers); explorer->installEventFilter(this);
    explorer->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(explorer,&QWidget::customContextMenuRequested,this,[this](const QPoint& position) {
        const auto* item=explorer->itemAt(position);
        if(!item)return;
        const auto id=item->data(0,Qt::UserRole).toString();
        const auto global=explorer->viewport()->mapToGlobal(position);
        if(item->data(0,Qt::UserRole+1).toBool())organizeProject(id,global);
        else showOriginalFileMenu(id,global);
    });
    explorerSplitter->addWidget(workspace); explorerSplitter->setStretchFactor(0,0); explorerSplitter->setStretchFactor(1,1);
    explorer->hide(); setCentralWidget(explorerSplitter);
    QWidget::setTabOrder(overviewSearch,overview);
    connect(explorerToggle,&QToolButton::toggled,this,&PreviewWindow::setExplorerVisible);
    auto openExplorerItem=[this](QTreeWidgetItem* item,bool gallery) {
        if(!item)return;
        const auto id=item->data(0,Qt::UserRole).toString();
        const bool folder=item->data(0,Qt::UserRole+1).toBool();
        if(folder && !gallery)return;
        const auto result=!folder?service->request({{"method","zoom"},{"id",id}}):
            service->request({{"method","layout"},{"layout","gallery"},{"project_filter",id}});
        if(!result["ok"].toBool()) { reportError(result["error"].toString()); refreshExplorer(); }
    };
    connect(explorer,&QTreeWidget::currentItemChanged,this,[openExplorerItem](QTreeWidgetItem* item,QTreeWidgetItem*) { openExplorerItem(item,false); });
    connect(explorer,&QTreeWidget::itemClicked,this,[openExplorerItem](QTreeWidgetItem* item,int) { openExplorerItem(item,false); });
    connect(explorer,&QTreeWidget::itemActivated,this,[openExplorerItem](QTreeWidgetItem* item,int) { openExplorerItem(item,true); });
    feedback=new PreviewStatus(previewBody);
    connect(addButton,&QToolButton::clicked,this,[this] {
        QJsonArray paths;
        const QString filters=QString(preview::richBackends?
            "All files (*);;Assets (*.ptex *.materialgraph.json *.png *.jpg *.jpeg *.webp *.bmp *.svg *.glb *.gltf *.obj *.stl *.ply *.fbx *.post *.vxz *.ovoxel *.mp4 *.m4v *.mov *.mkv *.webm *.avi *.ogv *.mpg *.mpeg *.wmv *.gif *.wav *.wave *.mp3 *.flac *.ogg *.oga *.opus *.m4a *.aac *.aiff *.aif *.wma *.ape)":
            "All files (*);;Images and graphs (*.png *.jpg *.jpeg *.webp *.bmp *.svg *.materialgraph.json)")+
            ";;Documents and code (*.md *.markdown *.txt *.rst *.log *.diff *.patch *.json *.jsonl *.yaml *.yml *.toml *.ini *.cfg *.csv *.tsv *.xml *.html *.css *.py *.gd *.gdshader *.tscn *.tres *.godot *.cpp *.h *.hpp *.rs *.js *.ts *.sh *.fish *.cmake)";
        for (const auto& path:QFileDialog::getOpenFileNames(this,"Add asset previews",QDir::homePath(),filters))
            paths.append(path);
        if (paths.isEmpty()) return;
        const auto result=service->request({{"method","open"},{"paths",paths}});
        if (!result["ok"].toBool()) reportError(result["error"].toString());
    });
    connect(closeAllButton,&QToolButton::clicked,this,[this] {
        if (!marked.isEmpty()) { closeMarked(); return; }
        const auto result=service->request({{"method","close_all"}});
        if (!result["ok"].toBool()) reportError(result["error"].toString());
    });
    connect(density,&QComboBox::activated,this,[this](int index) {
        QJsonObject request{{"method","layout"},{"layout",index==6?"gallery":index==5?"projects":index==4?"overview":index==0?"single":"grid"}};
        if (index>0 && index<4) request["grid_size"]=index+1;
        const auto result=service->request(request);
        if (!result["ok"].toBool()) reportError(result["error"].toString());
    });
    connect(syncButton,&QCheckBox::toggled,this,[this](bool value) { service->request({{"method","compare"},{"camera_sync",value}}); });
    auto navigate=[this](int delta) {
        if (projectGrid->isVisible()) {
            const auto target=projectGrid->adjacentHovered(delta);
            if (target.isEmpty()) return;
            // Unload the hovered native surface only after moving focus away.
            canvas->setFocus(Qt::OtherFocusReason);
            const int previousDirection=service->projectDirection; service->projectDirection=delta;
            const auto result=service->request({{"method","select"},{"id",target},{"make_current",true}});
            if(!result["ok"].toBool())service->projectDirection=previousDirection;
            const auto entry=service->entries.value(service->selected);
            if (entry && entry->surface) entry->surface->setFocus(Qt::OtherFocusReason);
            if (!result["ok"].toBool()) reportError(result["error"].toString());
            return;
        }
        if (overviewVisible()) {
            if (service->layout=="overview") {
                overview->setFocus(Qt::ShortcutFocusReason);
                overview->moveSelection(delta);
                return;
            }
            if (!(delta<0?previous:next)->isEnabled()) return;
            canvas->setFocus(Qt::OtherFocusReason);
            const auto result=service->navigate(delta); overview->select(service->selected,true);
            activateWindow();
            if (!result["ok"].toBool()) reportError(result["error"].toString());
            return;
        }
        if (!(delta<0?previous:next)->isEnabled()) return;
        // Move focus before destroying a native view so the next key still
        // reaches this window after the focused OpenGL child is unloaded.
        canvas->setFocus(Qt::OtherFocusReason);
        const auto result=service->navigate(delta);
        activateWindow();
        const auto entry=service->entries.value(service->selected);
        if (entry && entry->surface) entry->surface->setFocus(Qt::OtherFocusReason);
        if (!result["ok"].toBool()) reportError(result["error"].toString());
    };
    connect(previous,&QToolButton::clicked,this,[navigate] { navigate(-1); });
    connect(next,&QToolButton::clicked,this,[navigate] { navigate(1); });
    connect(selection,&QComboBox::activated,this,[this](int index) { service->request({{"method","select"},{"id",selection->itemData(index).toString()}}); });
    auto* left=new QShortcut(this); left->setKeys({QKeySequence("Left"),QKeySequence("Alt+Left")});
    connect(left,&QShortcut::activated,this,[navigate] { navigate(-1); });
    auto* right=new QShortcut(this); right->setKeys({QKeySequence("Right"),QKeySequence("Alt+Right")});
    connect(right,&QShortcut::activated,this,[navigate] { navigate(1); });
    for (const auto& binding : {std::pair{"E","edges"},std::pair{"M","triangles"},std::pair{"5","orthographic"},std::pair{"Ctrl+Alt+Q","four_view"}}) {
        auto* shortcut=new QShortcut(QKeySequence(binding.first),this);
        if (QString(binding.first)=="5") {
            // Qt normalizes the keypad center to plain Clear with Num Lock off.
            shortcut->setKeys({QKeySequence("5"),QKeySequence(int(Qt::KeypadModifier)|int(Qt::Key_5)),
                QKeySequence(Qt::Key_Clear)});
        }
        modelShortcuts.append(shortcut);
        shortcut->setAutoRepeat(false);
        connect(shortcut,&QShortcut::activated,this,[this,key=QString(binding.second)] {
            const auto entry=service->entries.value(service->selected);
            if (!entry) return;
            const auto kind=entry->config["kind"].toString();
            if (kind!="model" && kind!="material") return;
            if(key=="four_view" && service->inspectionId==service->selected)return;
            const bool value=entry->config["settings"].toObject()[key].toBool(key=="triangles");
            const auto result=service->request({{"method","settings"},{"id",service->selected},
                {"settings",QJsonObject{{key,!value}}}});
            if (!result["ok"].toBool()) reportError(result["error"].toString());
        });
    }
    toggleImageShortcut=new QShortcut(QKeySequence(Qt::Key_T),this);
    toggleImageShortcut->setAutoRepeat(false);
    toggleImageShortcut->setEnabled(false);
    connect(toggleImageShortcut,&QShortcut::activated,this,[this] {
        const auto entry=service->entries.value(service->selected);
        if (!entry) return;
        const auto result=service->request({{"method","select"},{"id",entry->config.value("toggle_with")}});
        if (!result["ok"].toBool()) reportError(result["error"].toString());
    });
    setupMenus(addButton);
    setupApplicationMenu();
    auto* back=new QShortcut(QKeySequence("Esc"),this); back->setAutoRepeat(false);
    connect(back,&QShortcut::activated,this,[this] {
        if (isFullScreen()) { leaveFullscreen(); return; }
        if (overviewSearch->isVisible() && !overviewSearch->text().isEmpty()) {
            overviewSearch->clear();
            overviewSearch->setFocus(Qt::ShortcutFocusReason);
            return;
        }
        const bool leavingFilteredOverview=overviewSearch->isVisible() && (service->overviewUnviewedOnly || service->overviewIncomingOnly);
        if (service->layout=="overview" && service->groupByProject && service->projectFilterId.isEmpty() && !leavingFilteredOverview &&
            service->inspectionId.isEmpty() && service->comparison.isEmpty()) return;
        canvas->setFocus(Qt::OtherFocusReason);
        QJsonObject request{{"method","layout"},{"layout","overview"},{"group_projects",true},{"project_filter",""}};
        if (leavingFilteredOverview) {
            request["overview_unviewed_only"]=false;
            request["overview_incoming_only"]=false;
        } else if (service->layout=="gallery" && service->overviewIncomingOnly) {
            request["overview_incoming_only"]=false;
        }
        if (overviewSearchReturn) {
            const auto& state=*overviewSearchReturn;
            request["group_projects"]=state.grouped;
            request["overview_unviewed_only"]=state.unviewedOnly;
            request["overview_incoming_only"]=state.incomingOnly;
            if (state.projectFilter=="@ungrouped" || service->projects.contains(state.projectFilter))
                request["project_filter"]=state.projectFilter;
        }
        const auto result=service->request(request);
        if (!result["ok"].toBool()) reportError(result["error"].toString());
    });
    fullscreenNotice=new FullscreenNotice(canvas);
    fullscreenNotice->exitRequested=[this] { leaveFullscreen(); };
    connect(qApp,&QApplication::focusChanged,this,[this](QWidget*,QWidget*) {
        const auto context=terminalFocus()?Qt::WidgetShortcut:Qt::WindowShortcut;
        for (auto* action:actions()) action->setShortcutContext(context);
        for (auto* shortcut:findChildren<QShortcut*>(QString(),Qt::FindDirectChildrenOnly)) shortcut->setContext(context);
    });
    QSettings settings(service->statePath+"/window.ini",QSettings::IniFormat);
    explorerWidth=std::clamp(settings.value("explorer_width",270).toInt(),170,600);
    explorerToggle->setChecked(settings.value("explorer_visible",false).toBool());
    const auto fraction=settings.value("codex_fraction",7.0/16.0).toDouble();
    if (std::isfinite(fraction) && fraction>=.15 && fraction<=.85) codexFraction=fraction;
    { QSignalBlocker block(thumbnailSize);
      thumbnailSize->setValue(settings.value("thumbnail_step",3).toInt());
      overview->setThumbnailStep(thumbnailSize->value()); }
    // Keep Qt’s native Alt mnemonics when the menu row is folded into the application button.
    menuBar()->setMaximumHeight(menuPinned?QWIDGETSIZE_MAX:0);
    styleChrome();
    layoutChrome();
    restoreGeometry(settings.value("geometry").toByteArray());
}
void PreviewWindow::setupApplicationMenu() {
    auto* menu=new QMenu(menuButton);
    const QList symbols{Chrome::Symbol::File,Chrome::Symbol::Grid,Chrome::Symbol::Navigate,
                        Chrome::Symbol::Settings,Chrome::Symbol::Info};
    for(auto* action:menuBar()->actions()) {
        auto* section=action->menu();
        if(!section)continue;
        // The pinned menu bar keeps its text labels and Alt mnemonics.
        auto* link=menu->addAction(Chrome::icon(symbols.value(menu->actions().size(),Chrome::Symbol::Menu)),section->title());
        link->setMenu(section);
    }
    menu->addSeparator();
    auto* pin=menu->addAction("Show menu bar");
    pin->setCheckable(true); pin->setShortcut(QKeySequence("Ctrl+M")); addAction(pin);
    connect(pin,&QAction::toggled,this,[this](bool checked) {
        menuPinned=checked;
        menuBar()->setMaximumHeight(checked?QWIDGETSIZE_MAX:0);
        QSettings settings(service->statePath+"/window.ini",QSettings::IniFormat);
        settings.setValue("menu_bar",checked);
    });
    QSettings settings(service->statePath+"/window.ini",QSettings::IniFormat);
    pin->setChecked(settings.value("menu_bar",false).toBool());
    connect(menu,&QMenu::aboutToShow,menuButton,[this] {menuButton->setDown(true);});
    connect(menu,&QMenu::aboutToHide,menuButton,[this] {menuButton->setDown(false);});
    connect(menuButton,&QToolButton::clicked,this,[this,menu] {
        menu->ensurePolished();
        menu->popup(Popup::below(menuButton,menu->sizeHint().width()));
    });
    auto* open=new QShortcut(QKeySequence("F10"),this);
    connect(open,&QShortcut::activated,this,[this] { if(menuButton->isVisible())menuButton->click(); });
}

void PreviewWindow::quickSwitch() {
    if(switcher) { switcher->raise(); return; }
    auto* popup=new Library::Switcher(this);
    switcher=popup;
    popup->thumbnail=[this](const QString& id){return overview->cachedThumbnail(id);};
    popup->chosen=[this](const QString& id,bool project) {
        QJsonObject command{{"method","zoom"},{"id",id}};
        if(project && !service->projects.contains(id)) {
            reportError("This project has been removed."); return;
        }
        if(project) {
            overviewSearchReturn.reset(); overviewSearch->clear();
            command={{"method","layout"},{"layout","overview"},{"project_filter",id},
                     {"overview_unviewed_only",false},{"overview_incoming_only",false}};
        }
        const auto result=service->request(command);
        if(!result["ok"].toBool())reportError(result["error"].toString());
    };
    QList<Library::Switcher::Target> rows;
    rows.reserve(service->entries.size()+service->projects.size());
    const auto projectName=[this](const QString& id){return service->projects.value(id).toObject()["label"].toString();};
    for(const auto& id:service->orderedProjects()) {
        const auto parent=service->projects.value(id).toObject()["parent"].toString();
        rows.append({id,projectName(id),parent.isEmpty()?QString("Project"):projectName(parent)+"  /  Project",{},true});
    }
    for(auto it=service->order.crbegin();it!=service->order.crend();++it) {
        const auto& config=service->entries.value(*it)->config;
        const auto project=projectName(config["project"].toString());
        const auto path=config["path"].toString();
        const auto detail=QStringList{config["kind"].toString().toUpper(),project.isEmpty()?"Ungrouped":project,
                                      QFileInfo(path).fileName()}.join("   ·   ");
        rows.append({*it,config["label"].toString(),detail,path,false});
    }
    popup->present(std::move(rows));
}

void PreviewWindow::refreshLibrary() {
    QHash<QString,int> counts;
    int fresh=0;
    const auto& members=service->membersByProject;
    for (auto it=members.cbegin();it!=members.cend();++it) {
        const auto& project=it.key();
        const auto count=int(it->size());
        counts[project.isEmpty()?QStringLiteral("@ungrouped"):project]+=count;
        const auto parent=service->projects.value(project)[QLatin1StringView("parent")].toString();
        if (!parent.isEmpty()) counts[parent]+=count;
        if (!service->matchesProject(project,service->projectFilterId)) continue;
        for (const auto& id:it.value()) {
            const auto entry=service->entries.value(id);
            if (entry && !entry->config.value(QLatin1StringView("viewed")).toBool()) ++fresh;
        }
    }
    const auto& filter=service->projectFilterId;
    library->all->showCount(service->entries.size());
    library->unseen->showCount(fresh);
    const auto inbox=service->incomingEntryIds();
    int pending=0;
    for(const auto& id:inbox)
        if(service->matchesProject(service->entries.value(id)->config.value("project").toString(),filter))++pending;
    library->inbox->showCount(pending);
    library->all->setChecked(filter.isEmpty() && !service->overviewUnviewedOnly && !service->overviewIncomingOnly);
    library->unseen->setChecked(service->overviewUnviewedOnly);
    library->inbox->setChecked(service->overviewIncomingOnly);
    library->updateProjects(service->orderedProjects(),service->projects,counts,filter);
}

void PreviewWindow::layoutChrome() {
    if(!menuButton || !library || !overview || !explorer)return;
    const bool plain=service->comparison.isEmpty() && service->inspectionId.isEmpty() && !isolatesPreview();
    const bool home=plain && service->layout=="overview";
    const bool gallery=plain && service->layout=="gallery";
    const bool projects=plain && service->layout=="projects";
    const bool wide=home && !isFullScreen() && workspace->width()>=840 && !explorerToggle->isChecked();
    const bool showRail=wide && workspace->height()>=350;
    if(library->isHidden() && showRail)refreshLibrary();
    library->setVisible(showRail);
    const int available=workspace->width()-(showRail?library->width():0);
    const int widthForButtons=width()-(marked.isEmpty()?0:120)-(inspectionMode->isHidden()?0:90)-(syncButton->isHidden()?0:100);
    // Keep persistent actions anchored at the trailing edge. Optional actions
    // consume the flexible title area before the layout switcher collapses.
    const bool fullModes=width()>=860 && widthForButtons>=770;
    overviewSearch->setPlaceholderText(width()<935?"Search":"Search previews");
    brand->setToolButtonStyle(width()>=975 && widthForButtons>=890?Qt::ToolButtonTextBesideIcon:Qt::ToolButtonIconOnly);
    previous->setVisible(!home && !projects && plain);
    next->setVisible(!home && !projects && plain);
    selection->setVisible(!home && !projects);
    position->setVisible(!home && !projects && widthForButtons>=1040);
    auto* toolbar=menuButton->parentWidget();
    toolbar->findChild<QToolButton*>("jumpTo")->setVisible(!home && widthForButtons>=870);
    for(auto* button:layouts) {
        button->setVisible(fullModes);
        button->setChecked(density->currentIndex()==button->property("index").toInt());
        button->setEnabled(density->isEnabled() && plain);
    }
    modeSwitch->setVisible(plain);
    const int switchWidth=fullModes?42:width()>=695 && widthForButtons>=618?120:49;
    if(density->minimumWidth()!=switchWidth)density->setFixedWidth(switchWidth);
    auto* open=toolbar->findChild<QToolButton*>("openFiles");
    open->setToolButtonStyle(width()<790?Qt::ToolButtonIconOnly:Qt::ToolButtonTextBesideIcon);
    open->setVisible(width()>=560 && widthForButtons>=462);
    explorerToggle->setVisible(widthForButtons>=595 || explorerToggle->isChecked());
    for(const char* name:{"referenceView","codexToggle"}) {
        auto* tool=toolbar->findChild<QToolButton*>(name);
        tool->setToolButtonStyle(Qt::ToolButtonIconOnly);
        tool->setVisible(widthForButtons>=500);
    }
    incomingButton->setVisible(widthForButtons>=400 || home || projects);
    projectTools->setVisible(home || projects || gallery);
    if(!(home || projects || gallery))return;
    auto* bar=static_cast<QHBoxLayout*>(projectTools->layout());
    const bool heading=projects && available>=452;
    bar->setStretch(2,heading?1:0);
    bar->setStretch(4,home || (projects && !heading)?1:0);
    projectFilter->setToolTip("Filter by project · "+projectFilter->currentText());
    projectDensity->setVisible(projects);
    dismissIncoming->setVisible(!projects && service->overviewIncomingOnly && !service->incoming.isEmpty());
    if(projects) {
        projectTools->setBackgroundRole(QPalette::Base);
        bar->setContentsMargins(12,6,12,6);
        bar->setSpacing(6);
        libraryTitle->setText("Projects"); libraryTitle->setToolTip({});
        libraryTitle->setVisible(heading);
        libraryCount->setNum(projectGrid->count()); libraryCount->setToolTip("Visible projects");
        libraryCount->setVisible(heading);
        sizeControls->hide(); unviewedOnly->hide(); incomingOnly->hide(); groupProjects->hide();
        const int filterWidth=qBound(136,available/4,272);
        projectFilter->setMinimumWidth(heading?filterWidth:82);
        projectFilter->setMaximumWidth(filterWidth);
        projectFilter->show();
        return;
    }
    if(gallery) {
        libraryTitle->hide(); libraryCount->hide(); sizeControls->hide();
        projectTools->setBackgroundRole(QPalette::AlternateBase);
        projectTools->layout()->setContentsMargins(6,4,6,4);
        projectTools->layout()->setSpacing(2);
        projectFilter->setMinimumWidth(65); projectFilter->setMaximumWidth(260); projectFilter->show();
        groupProjects->setVisible(!service->overviewIncomingOnly); groupProjects->setText({});
        incomingOnly->setText({}); incomingOnly->show(); unviewedOnly->hide();
        dismissIncoming->setText({}); dismissIncoming->setIcon(Chrome::icon(Chrome::Symbol::Close));
        dismissIncoming->setAccessibleName("Dismiss all incoming previews");
        return;
    }
    projectTools->setBackgroundRole(QPalette::Base);
    projectFilter->setMinimumWidth(85); projectTools->layout()->setSpacing(6);
    dismissIncoming->setIcon({}); dismissIncoming->setText(available<640?"Dismiss":"Dismiss all");
    projectTools->layout()->setContentsMargins(showRail?16:10,showRail?7:5,showRail?14:10,showRail?2:5);
    groupProjects->setVisible(home || gallery);
    groupProjects->setText(available<645?QString():QString("Group"));
    projectFilter->setVisible(!showRail);
    projectFilter->setMaximumWidth(224);
    unviewedOnly->setVisible(home && !showRail);
    incomingOnly->setVisible(gallery || (home && !showRail));
    unviewedOnly->setText(available<615?QString():QString("New"));
    incomingOnly->setText(available<615?QString():QString("Incoming"));
    unviewedOnly->setAccessibleName("New only"); incomingOnly->setAccessibleName("Incoming only");
    libraryTitle->setVisible(showRail);
    if(showRail) {
        const auto& project=service->projectFilterId;
        const auto title=overview->searching()?QString("Search results"):service->overviewUnviewedOnly?QString("New"):
            service->overviewIncomingOnly?QString("Incoming"):project.isEmpty()?
                (service->groupByProject && !service->projects.isEmpty()?QString("Collections"):QString("All previews")):
            project=="@ungrouped"?QString("Ungrouped"):service->projects.value(project).toObject()["label"].toString();
        libraryTitle->setToolTip(title);
        const int reserve=350+(dismissIncoming->isHidden()?0:105);
        libraryTitle->setText(libraryTitle->fontMetrics().elidedText(title,Qt::ElideRight,std::max(90,available-reserve)));
    }
    libraryCount->setVisible(showRail);
    sizeControls->setVisible(home && (showRail || available>=755));
}

void PreviewWindow::styleChrome() {
    auto* toolbar=findChild<QToolBar*>("previewToolbar");
    const bool dark=Theme::effective()=="dark";
    // Qt caches resolved palette roles on widgets with their own style
    // sheets. Refresh the embedded panels without recreating native views.
    for(auto* panel:findChildren<QWidget*>()) {
        const auto& name=panel->objectName();
        if(name=="inspectionPanel" || name=="materialGraph" || name=="selectionView" ||
           name=="comparisonSearch" || name=="referenceEditor" || panel->property("agentAction").toBool())
            panel->setStyleSheet(panel->styleSheet());
    }
    const auto controls=Theme::controls(dark);
    toolbar->setStyleSheet(controls);
    projectTools->setAutoFillBackground(true); projectTools->setBackgroundRole(QPalette::Base);
    library->restyle();
    galleryShelf->setAutoFillBackground(true); galleryShelf->setBackgroundRole(QPalette::AlternateBase);
    gallerySplitter->setStyleSheet("QSplitter::handle { background:palette(mid); }");
    menuBar()->setStyleSheet(R"(
        QMenuBar { background:palette(alternate-base); padding:1px 4px; }
        QMenuBar::item { background:transparent; border-radius:5px; padding:3px 7px; }
        QMenuBar::item:selected { background:palette(midlight); }
        QMenuBar::item:pressed { background:palette(mid); }
    )");
    projectTools->setStyleSheet(controls);

    explorer->viewport()->setCursor(Qt::PointingHandCursor);
    explorer->setStyleSheet(Theme::scrollBar()+R"(
        QTreeWidget {background:palette(alternate-base);border:none;padding:5px;}
        QTreeWidget::item {padding:4px 2px;border-radius:5px;}
        QTreeWidget::item:hover:!selected {background:palette(midlight);}
        QTreeWidget::item:selected {background:palette(highlight);color:palette(highlighted-text);}
    )");
}
PreviewWindow::~PreviewWindow() {
    if(comparisonPicker) {
        comparisonGrid=nullptr;comparisonSearch=nullptr;
        comparisonPicker->disconnect(this);
        delete comparisonPicker.data();
    }
    QSettings settings(service->statePath+"/window.ini",QSettings::IniFormat);
    settings.setValue("codex_fraction",codexFraction);
    settings.setValue("explorer_width",explorer->isHidden()?explorerWidth:explorer->width());
}
void PreviewWindow::setExplorerVisible(bool visible) {
    if(!visible && !explorer->isHidden())explorerWidth=explorer->width();
    explorer->setVisible(visible && !isFullScreen());
    if(visible) {
        refreshExplorer();
        const int sidebar=std::min(explorerWidth,std::max(170,width()/3));
        explorerSplitter->setSizes({sidebar,std::max(250,width()-sidebar-5)});
    } else if(explorer->hasFocus())canvas->setFocus(Qt::OtherFocusReason);
    QSettings settings(service->statePath+"/window.ini",QSettings::IniFormat);
    settings.setValue("explorer_visible",visible); settings.setValue("explorer_width",explorerWidth);
}
void PreviewWindow::organizeProject(const QString& id,const QPoint& position) {
    if(!service->projects.contains(id))return;
    QMenu menu(this);
    auto* move=menu.addMenu("Move to Project");
    move->setToolTipsVisible(true);
    bool hasGroups=false;
    for(const auto& value:service->projects)if(value.toObject()["parent"]==id) { hasGroups=true; break; }
    move->setEnabled(!hasGroups);
    auto assign=[this,id](const QString& parent) {
        const auto result=service->request({{"method","project"},{"id",id},{"parent",parent}});
        if(!result["ok"].toBool())reportError(result["error"].toString());
    };
    for(const auto& candidate:service->orderedProjects()) {
        const auto metadata=service->projects.value(candidate).toObject();
        if(candidate==id || !metadata.value("parent").toString().isEmpty())continue;
        const auto name=metadata["label"].toString();
        auto label=move->fontMetrics().elidedText(name.simplified(),Qt::ElideMiddle,qBound(160,width()-120,340));
        auto* action=move->addAction(projectIcon(candidate),label.replace("&","&&"));
        action->setToolTip(Qt::convertFromPlainText(name));
        action->setCheckable(true); action->setChecked(service->projects.value(id).toObject()["parent"]==candidate);
        connect(action,&QAction::triggered,this,[assign,candidate] { assign(candidate); });
    }
    if(!move->actions().isEmpty())move->addSeparator();
    connect(move->addAction("New Project…"),&QAction::triggered,this,[this,assign] {
        bool accepted=false;
        const auto label=QInputDialog::getText(this,"New Project","Project name",QLineEdit::Normal,{},&accepted).trimmed();
        if(!accepted || label.isEmpty())return;
        const auto parent="project-"+QUuid::createUuid().toString(QUuid::Id128).left(16);
        const auto result=service->request({{"method","project"},{"id",parent},{"label",label}});
        if(!result["ok"].toBool()) { reportError(result["error"].toString()); return; }
        assign(parent);
    });
    if(!service->projects.value(id).toObject()["parent"].toString().isEmpty())
        connect(menu.addAction("Move Out of Project"),&QAction::triggered,this,[assign] { assign({}); });
    menu.exec(position);
}
void PreviewWindow::refreshExplorer() {
    // Compare only the fields the tree presents. A change of current preview,
    // viewed status or camera cannot change the hierarchy or its expansion.
    QList<ExplorerRow> groups;
    const auto& files=service->sources;
    groups.reserve(service->projects.size()+1);
    for(const auto& id:service->orderedProjects()) {
        const auto group=service->projects.value(id).toObject();
        groups.append({id,group["label"].toString(),group["parent"].toString()});
    }
    if(service->membersByProject.contains(QString()))groups.append(ExplorerRow{{},"Ungrouped",{}});
    const QSignalBlocker blocker(explorer);
    const bool rebuilt=groups!=explorerGroups || files!=explorerFiles;
    if(rebuilt) {
        QMap<QString,bool> expanded;
        for(QTreeWidgetItemIterator it(explorer);*it;++it)if((*it)->data(0,Qt::UserRole+1).toBool())
            expanded[(*it)->data(0,Qt::UserRole).toString()]=(*it)->isExpanded();
        explorerItems.clear();
        explorer->clear();
        QHash<QString,QList<const preview::LibrarySource*>> members;
        for(const auto& file:files)members[file.project].append(&file);
        QHash<QString,QTreeWidgetItem*> folders;
        for(const auto& group:std::as_const(groups)) {
            auto* folder=group.parent.isEmpty()?new QTreeWidgetItem(explorer,{group.label}):
                new QTreeWidgetItem(folders.value(group.parent),{group.label});
            folders[group.id]=folder;
            folder->setData(0,Qt::UserRole+1,true);
            folder->setData(0,Qt::UserRole,group.id.isEmpty()?QString("@ungrouped"):group.id);
            folder->setIcon(0,Chrome::icon(Chrome::Symbol::Folder));
            folder->setToolTip(0,group.label+"\nDouble-click or press Enter to open Gallery");
            for(const auto* entry:members.value(group.id)) {
                auto* file=new QTreeWidgetItem(folder,{entry->label});
                explorerItems.insert(entry->id,file);
                file->setData(0,Qt::UserRole,entry->id);
                file->setIcon(0,Chrome::icon(Chrome::Symbol::File));
                file->setToolTip(0,entry->label+"\n"+entry->path);
            }
            folder->setExpanded(expanded.value(folder->data(0,Qt::UserRole).toString(),false));
        }
        explorerGroups=std::move(groups);
        explorerFiles=files;
    }
    if(rebuilt || explorerSelection!=service->selected) {
        if (auto* file=explorerItems.value(service->selected)) {
            const bool reveal=!explorerSelection.isEmpty() && explorerSelection!=service->selected;
            auto* target=file;
            for(auto* folder=file->parent();folder;folder=folder->parent()) {
                if(reveal)folder->setExpanded(true);
                else if(!folder->isExpanded())target=folder;
            }
            explorer->setCurrentItem(target);
            if(reveal)explorer->scrollToItem(file);
        }
        explorerSelection=service->selected;
    }
}
QJsonObject PreviewWindow::explorerPresentation() const {
    auto geometry=[this](const QWidget* widget,const QRect& rect) {
        const auto at=widget->mapTo(this,rect.topLeft());
        return QJsonObject{{"x",at.x()},{"y",at.y()},{"width",rect.width()},{"height",rect.height()}};
    };
    auto result=geometry(explorer,explorer->rect());
    result["visible"]=explorer->isVisible(); result["expanded"]=explorerToggle->isChecked();
    result["toggle"]=geometry(explorerToggle,explorerToggle->rect());
    QJsonArray groups;
    for(QTreeWidgetItemIterator it(explorer);*it;++it) {
        const auto* folder=*it;
        if(!folder->data(0,Qt::UserRole+1).toBool())continue;
        auto group=geometry(explorer->viewport(),explorer->visualItemRect(folder));
        group["id"]=folder->data(0,Qt::UserRole).toString(); group["label"]=folder->text(0); group["expanded"]=folder->isExpanded();
        group["parent"]=folder->parent()?folder->parent()->data(0,Qt::UserRole).toString():QString();
        QJsonArray files;
        for(int j=0;j<folder->childCount();++j) {
            const auto* file=folder->child(j);
            if(file->data(0,Qt::UserRole+1).toBool())continue;
            auto row=geometry(explorer->viewport(),explorer->visualItemRect(file));
            row["id"]=file->data(0,Qt::UserRole).toString(); row["label"]=file->text(0); row["selected"]=file->isSelected(); files.append(row);
        }
        group["files"]=files; groups.append(group);
    }
    result["groups"]=groups; return result;
}
void PreviewWindow::compareWith() {
    if(comparisonPicker) { comparisonPicker->raise();comparisonPicker->activateWindow();return; }
    const auto source=service->entries.value(service->selected);
    if(!source || comparisonGroup(source->config).isEmpty())return;
    comparisonSource=service->selected;
    auto* dialog=new QDialog(this);comparisonPicker=dialog;
    dialog->setObjectName("comparisonPicker");dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle("Compare with "+source->config["label"].toString());
    dialog->setMinimumSize(340,280);
    dialog->resize(std::clamp(width()-80,360,840),std::clamp(height()-80,320,600));
    auto* layout=new QVBoxLayout(dialog);layout->setContentsMargins(8,8,8,8);layout->setSpacing(6);
    comparisonSearch=new QLineEdit(dialog);comparisonSearch->setObjectName("comparisonSearch");
    comparisonSearch->setPlaceholderText("Search previews…");comparisonSearch->setAccessibleName("Search comparison previews");
    comparisonSearch->setStyleSheet(Theme::fields());
    comparisonSearch->addAction(Chrome::icon(Chrome::Symbol::Search),QLineEdit::LeadingPosition)->setEnabled(false);
    comparisonSearch->setClearButtonEnabled(true);layout->addWidget(comparisonSearch);
    // This grid only displays cache entries; the existing window queue serves
    // its visible demand, retaining the shared decode/process limits.
    comparisonGrid=new OverviewGrid(&service->cache,{},dialog,true);
    comparisonGrid->setObjectName("comparisonChoices");comparisonGrid->setAccessibleName("Comparison previews");
    comparisonGrid->keyFor=overview->keyFor;layout->addWidget(comparisonGrid,1);
    auto* buttons=new QDialogButtonBox(QDialogButtonBox::Cancel,dialog);layout->addWidget(buttons);
    connect(buttons,&QDialogButtonBox::rejected,dialog,&QDialog::reject);
    connect(comparisonSearch,&QLineEdit::textChanged,this,[this] { refreshComparisonPicker(); });
    comparisonGrid->viewportChanged=[this] {
        if(comparisonGrid)overview->selectionDemand(comparisonGrid->visibleIds(),true);
        if(overview->viewportChanged)overview->viewportChanged();
    };
    comparisonGrid->activated=[this,dialog,sourceId=comparisonSource](const QString& id) {
        if(comparisonPicker!=dialog || !dialog->isVisible())return;
        const auto result=service->request({{"method","compare"},{"ids",QJsonArray{sourceId,id}},{"camera_sync",true}});
        if(!result["ok"].toBool()) { reportError(result["error"].toString());return; }
        if(comparisonPicker)comparisonPicker->accept();
    };
    connect(comparisonSearch,&QLineEdit::returnPressed,this,[this] {
        if(comparisonGrid && !comparisonGrid->selectedId().isEmpty())comparisonGrid->activated(comparisonGrid->selectedId());
    });
    connect(dialog,&QDialog::finished,this,[this,dialog] {
        if(comparisonPicker!=dialog)return;
        comparisonPicker.clear();comparisonGrid=nullptr;comparisonSearch=nullptr;comparisonSource.clear();
        overview->selectionDemand({},false);service->watchers();scheduleThumbnailPreparation();
    });
    prepareThumbnails();refreshComparisonPicker();
    dialog->open();comparisonGrid->setFocus(Qt::OtherFocusReason);
}
void PreviewWindow::refreshComparisonPicker() {
    if(!comparisonPicker || !comparisonGrid)return;
    const auto source=service->entries.value(comparisonSource);
    if(!source || comparisonGroup(source->config).isEmpty()) { comparisonPicker->reject();return; }
    const auto query=comparisonSearch->text().trimmed();
    QList<OverviewGrid::Item> choices;
    for(const auto& id:service->order) {
        const auto entry=service->entries.value(id);const auto& config=entry->config;
        if(id==comparisonSource || comparisonGroup(config)!=comparisonGroup(source->config))continue;
        const auto project=config["project"].toString();
        const auto projectLabel=service->projects.value(project).toObject()["label"].toString(project.isEmpty()?"Ungrouped":project);
        if(!query.isEmpty() && !(config["label"].toString()+"\n"+config["path"].toString()+"\n"+projectLabel).contains(query,Qt::CaseInsensitive))continue;
        choices.append({id,config["label"].toString(),config["path"].toString(),config["kind"].toString(),project,projectLabel,
                        {},{},config.value("viewed").toBool()});
    }
    comparisonGrid->setItems(std::move(choices),comparisonGrid->selectedId());
    overview->selectionDemand(comparisonGrid->visibleIds(),true);
}
void PreviewWindow::toggleFullscreen(bool focusPreview) {
    if (isFullScreen()) { leaveFullscreen(); return; }
    fullscreenFocus=focusPreview;
    setWindowState((windowState() & ~Qt::WindowMinimized) | Qt::WindowFullScreen);
}
void PreviewWindow::leaveFullscreen() {
    if (!isFullScreen()) return;
    setWindowState(windowedState);
    if (!(windowedState & Qt::WindowMaximized) && windowedGeometry.isValid()) setGeometry(windowedGeometry);
}
void PreviewWindow::fullscreenChanged() {
    const bool full=isFullScreen();
    fullscreenMode=full;
    if (!full) fullscreenFocus=false;
    fullscreenAction->setChecked(full);
    layoutChrome();
    menuBar()->setVisible(!full);
    findChild<QToolBar*>("previewToolbar")->setVisible(!full);
    explorer->setVisible(!full && explorerToggle->isChecked());
    feedback->sync();
    for (const auto& entry:service->entries) if (entry->card) {
        auto* card=static_cast<PreviewCard*>(entry->card);
        card->setFullscreen(full);
        card->activity();
    }
    if (full && isVisible()) fullscreenNotice->announce();
    else fullscreenNotice->dismiss();
}
QJsonObject PreviewWindow::presentation() const {
    QJsonObject picker{{"visible",comparisonPicker && comparisonPicker->isVisible()}};
    if(comparisonPicker && comparisonGrid && comparisonSearch) {
        const auto at=comparisonPicker->mapToGlobal(QPoint())-mapToGlobal(QPoint());
        const auto searchAt=comparisonSearch->mapTo(comparisonPicker,QPoint());
        picker["x"]=at.x();picker["y"]=at.y();picker["width"]=comparisonPicker->width();picker["height"]=comparisonPicker->height();
        picker["source"]=comparisonSource;picker["query"]=comparisonSearch->text();
        picker["search"]=QJsonObject{{"x",searchAt.x()},{"y",searchAt.y()},{"width",comparisonSearch->width()},{"height",comparisonSearch->height()}};
        picker["grid"]=comparisonGrid->describe(comparisonPicker);
    }
    const auto modePosition=inspectionMode->mapTo(const_cast<PreviewWindow*>(this),QPoint());
    const auto picked=service->entries.value(service->selected);
    const bool inactive=selection->isHidden();
    const auto label=inactive && picked?picked->config.value("label").toString():selection->currentText();
    const auto path=inactive && picked?label+"\n"+picked->config.value("path").toString():selection->toolTip();
    QStringList markedIds;
    for (const auto& id:service->order) if (marked.contains(id)) markedIds.append(id);
    const auto sidebar=codexPanel?codexPanel->describe(const_cast<PreviewWindow*>(this)):QJsonObject{};
    const auto closePosition=closeAllButton->mapTo(const_cast<PreviewWindow*>(this),QPoint());
    auto box=[this](const QWidget* widget) {
        const auto pos=widget->mapTo(this,QPoint());
        return QJsonObject{{"x",pos.x()},{"y",pos.y()},{"width",widget->width()},{"height",widget->height()},{"visible",widget->isVisible()}};
    };
    auto filter=[&](QCheckBox* button,QToolButton* row) {
        auto result=library->isVisible()?box(row):box(button);
        result["checked"]=button->isChecked(); return result;
    };
    QJsonArray modes;
    for(auto* button:layouts)modes.append(box(button));
    return {{"fullscreen",isFullScreen()},{"single_preview",isolatesPreview()},
        {"library",QJsonObject{{"visible",library->isVisible()},{"all",box(library->all)},{"projects",box(library->projects)},{"project_rows",library->projects->count()},
            {"group",box(groupProjects)},{"home",box(brand)},{"search",box(overviewSearch)},{"modes",modes},
            {"size",box(thumbnailSize)},{"step",thumbnailSize->value()},{"menu",box(menuButton)},
            {"switcher",switcher && switcher->isVisible()}}},
        {"explorer",explorerPresentation()},
        {"project_filter",box(projectFilter)},{"project_density",box(projectDensity)},
        {"incoming_button",box(incomingButton)},{"incoming_panel",incomingPresentation()},
        {"selection_control",QJsonObject{{"id",inactive?service->selected:selection->currentData().toString()},
            {"text",picked?label:QString()},{"visible",selection->isVisible()},{"tooltip",picked?path:QString()}}},
        {"comparison_picker",picker},
        {"marked",QJsonArray::fromStringList(markedIds)},
        {"close_selected",QJsonObject{{"x",closePosition.x()},{"y",closePosition.y()},{"width",closeAllButton->width()},
            {"height",closeAllButton->height()},{"visible",closeAllButton->isVisible() && !marked.isEmpty()},{"enabled",!marked.isEmpty()}}},
        {"x",x()},{"y",y()},{"width",width()},{"height",height()},
        {"active",isActiveWindow()},{"exposed",windowHandle() && windowHandle()->isExposed()},
        {"menu_visible",menuBar()->isVisible() && menuPinned},{"overview",overview->describe(const_cast<PreviewWindow*>(this))},
        {"unviewed_filter",filter(unviewedOnly,library->unseen)},
        {"incoming_filter",filter(incomingOnly,library->inbox)},
        {"dismiss_incoming",QJsonObject{{"x",dismissIncoming->mapTo(this,QPoint()).x()},{"y",dismissIncoming->mapTo(this,QPoint()).y()},
            {"width",dismissIncoming->width()},{"height",dismissIncoming->height()},{"visible",dismissIncoming->isVisible()},
            {"enabled",dismissIncoming->isEnabled()}}},
        {"projects",projectGrid->describe(const_cast<PreviewWindow*>(this))},
        {"gallery",QJsonObject{{"visible",gallerySplitter->isVisible()},{"selected",service->selected},{"sidebar_width",overview->width()}}},
        {"toolbar_visible",findChild<QToolBar*>("previewToolbar")->isVisible()},
        {"inspection_mode",inspectionMode->currentData().toString()},
        {"mode_control",QJsonObject{{"x",modePosition.x()},{"y",modePosition.y()},{"width",inspectionMode->width()},
            {"height",inspectionMode->height()},{"visible",inspectionMode->isVisible()},{"enabled",inspectionMode->isEnabled()}}},
        {"agent",sidebar},{"codex",sidebar},
        {"codex_fraction",codexFraction},
        {"reference_controls",referenceControls()},
        {"status_visible",feedback->isVisible()},
        {"notice",fullscreenNotice->describe(const_cast<PreviewWindow*>(this))}};
}
QJsonObject PreviewWindow::referenceControls() const {
    QJsonObject controls;
    for (const auto& name:{"codexToggle","referenceView","referenceWindow","attachPng","codexReconnect","codexCollapse"}) {
        if (auto* widget=findChild<QWidget*>(name)) {
            auto at=widget->mapTo(const_cast<PreviewWindow*>(this),QPoint());
            controls[name]=QJsonObject{{"x",at.x()},{"y",at.y()},{"width",widget->width()},{"height",widget->height()},{"visible",widget->isVisible()}};
        }
    }
    for (const auto* name:{"agyDraft","agySend"}) {
        for (auto* widget:findChildren<QWidget*>(name)) if (widget->isVisible()) {
            const auto at=widget->mapTo(this,QPoint());
            controls[name]=QJsonObject{{"x",at.x()},{"y",at.y()},{"width",widget->width()},{"height",widget->height()},{"enabled",widget->isEnabled()}};
            break;
        }
    }
    if (auto* editor=findChild<QDialog*>("referenceEditor")) {
        QJsonObject widgets;
        for (auto* widget:editor->findChildren<QWidget*>()) {
            QString name=widget->objectName();
            if (auto* button=qobject_cast<QAbstractButton*>(widget)) name=button->text();
            if (name.isEmpty() || !widget->isVisible()) continue;
            auto at=widget->mapToGlobal(QPoint())-mapToGlobal(QPoint());
            widgets[name]=QJsonObject{{"x",at.x()},{"y",at.y()},{"width",widget->width()},{"height",widget->height()}};
        }
        controls["editor"]=widgets;
    }
    return controls;
}
void PreviewWindow::composeNotice(QPainter& painter) {
    feedback->compose(painter,this);
    fullscreenNotice->compose(painter,this);
}
void PreviewWindow::present(bool activate) {
    // Repeated GUI requests must not undo maximized/fullscreen or desktop placement.
    const bool wasVisible=isVisible();
    if (isMinimized()) setWindowState(windowState() & ~Qt::WindowMinimized);
    show();
    if (!wasVisible && isFullScreen()) fullscreenNotice->announce();
    const auto keepOnScreen=[this] {
        if (isMaximized() || isFullScreen()) return;
        QList<QRect> screens;
        if (auto* primary=QGuiApplication::primaryScreen()) screens.append(primary->availableGeometry());
        for (auto* screen:QGuiApplication::screens())
            if (screen!=QGuiApplication::primaryScreen()) screens.append(screen->availableGeometry());
        const QRect frame=frameGeometry();
        const QRect fitted=fitWindowFrame(frame,screens);
        if (fitted==frame) return;
        const QSize decoration=frame.size()-size();
        resize(fitted.size()-decoration);
        move(pos()+fitted.topLeft()-frameGeometry().topLeft());
    };
    keepOnScreen();
    // X11 frame decorations become authoritative after the window is mapped.
    QTimer::singleShot(0,this,keepOnScreen);
    if(activate) { raise(); activateWindow(); }
    // A rapid hide/show can retain QWindow focus after QWidget has cleared
    // its active window. No new native focus change then restores shortcuts
    // or hover targeting. Repair only that metadata when we already own focus.
    if (windowHandle() && windowHandle()->isActive() && !QApplication::activeWindow() &&
        !QApplication::activePopupWidget() && !QApplication::activeModalWidget()) {
        QT_WARNING_PUSH
        QT_WARNING_DISABLE_DEPRECATED
        QApplication::setActiveWindow(this);
        QT_WARNING_POP
    }
}
void PreviewWindow::refreshViewActions() {
    const auto selected=service->entries.value(service->selected);
    const bool ready=selected && selected->active && selected->view && selected->view->metrics()["loads"].toInt()>0;
    saveAction->setEnabled(ready);
    copyAction->setEnabled(saveAction->isEnabled());
    const bool model=ready && (selected->config["kind"]=="model" || selected->config["kind"]=="material");
    fitAction->setEnabled(ready && previewPresentation(selected->config["kind"].toString()).fit);
    for (auto* item:modelActions) item->setEnabled(model);
    for (auto* item:modelShortcuts) item->setEnabled(model);
}
void PreviewWindow::navigation(bool step) {
    refreshComparisonPicker();
    refreshExplorer();
    if (hoverTarget!=service->selected) {
        hoverTarget=service->selected;
        hoverPosition=QCursor::pos();
    }
    const bool projectLayout=service->layout=="projects", overviewLayout=service->layout=="overview", galleryLayoutActive=service->layout=="gallery";
    // A step keeps the existing filter and membership. The visible picker
    // already holds their order, including the current project hierarchy.
    const auto navigationOrder=step && pickerFiles==service->sources && pickerIds.contains(service->selected)
        ?pickerIds:(service->layout=="single" || galleryLayoutActive)?service->overviewOrder():service->order;
    const int raw=int(navigationOrder.indexOf(service->selected)), n=navigationOrder.size();
    const bool showPicker=!(overviewLayout || projectLayout) || !service->inspectionId.isEmpty() ||
        !service->comparison.isEmpty() || isolatesPreview();
    if(showPicker) {
        // Filters can hide a saved selection after restoration or background
        // membership changes. Keep its actual name in the picker regardless.
        auto pickerOrder=navigationOrder;
        if(service->entries.contains(service->selected) && raw<0)pickerOrder.append(service->selected);
        QSignalBlocker block(selection);
        if (pickerIds!=pickerOrder || pickerFiles!=service->sources) {
            selection->clear();
            for (const auto& id:pickerOrder) selection->addItem(service->entries.value(id)->config.value("label").toString(),id);
            pickerFiles=service->sources;
            pickerIds=pickerOrder;
        }
        selection->setCurrentIndex(raw<0 && pickerOrder.size()>n?n:raw);
        selection->setEnabled(!pickerOrder.isEmpty());
        const auto currentEntry=service->entries.value(service->selected);
        selection->setToolTip(currentEntry?selection->currentText()+"\n"+currentEntry->config["path"].toString():QString());
    }
    const int i=std::max(0,raw);
    const int count=service->pageSize();
    previous->setEnabled(n>0 && (raw<0 || i/count>0));
    next->setEnabled(n>0 && (raw<0 || (i/count+1)*count<n));
    closeAllButton->setEnabled(!service->order.isEmpty());
    refreshMarked();
    closeAction->setEnabled(service->entries.contains(service->selected));
    reopenAction->setEnabled(!service->closeHistory.isEmpty() &&
        (service->inspectionId.isEmpty() || service->closeHistory.last().entries.isEmpty()));
    const auto selected=service->entries.value(service->selected);
    refreshViewActions();
    const auto alternate=selected ? service->entries.value(selected->config.value("toggle_with").toString()) : nullptr;
    toggleImageShortcut->setEnabled(service->layout=="single" && service->comparison.isEmpty() &&
        alternate && alternate->config.value("toggle_with").toString()==service->selected);
    { QSignalBlocker b(groupProjects); groupProjects->setChecked(service->groupByProject); }
    { QSignalBlocker b(unviewedOnly); unviewedOnly->setChecked(service->overviewUnviewedOnly); }
    { QSignalBlocker b(incomingOnly); incomingOnly->setChecked(service->overviewIncomingOnly); }
    { QSignalBlocker b(projectDensity); projectDensity->setCurrentIndex(service->projectGridSize==0?0:service->projectGridSize-1); }
    if (!step) { QSignalBlocker b(projectFilter);
      const auto ids=service->orderedProjects();
      auto label=[this](const QString& id) {
          const auto metadata=service->projects.value(id).toObject();
          return (metadata.value("parent").toString().isEmpty()?QString():QString("    ↳ "))+metadata["label"].toString();
      };
      bool changed=projectFilter->count()!=ids.size()+2;
      if(!changed)for(int at=0;at<ids.size();++at)
          if(projectFilter->itemData(at+1)!=ids[at] || projectFilter->itemText(at+1)!=label(ids[at])) { changed=true; break; }
      if(changed) {
          projectFilter->clear(); projectFilter->addItem(Chrome::icon(Chrome::Symbol::Folder),"All projects",QString());
          for(const auto& id:ids)projectFilter->addItem(projectIcon(id),label(id),id);
          projectFilter->addItem(Chrome::icon(Chrome::Symbol::Inbox),"Ungrouped","@ungrouped");
      }
      projectFilter->setCurrentIndex(projectFilter->findData(service->projectFilterId)); }
    QSignalBlocker densityBlock(density);
    density->setCurrentIndex(service->layout=="gallery"?6:service->layout=="projects"?5:service->layout=="overview"?4:service->layout=="single"?0:service->gridSize-1);
    density->setEnabled(service->comparison.isEmpty());
    if (inspectAction) {
        inspectAction->setEnabled(selected && selected->config["kind"]=="model");
        inspectAction->setText(service->inspectionId.isEmpty()?"Inspect &3D":"Return to &Preview");
    }
    {
        const bool model=selected && selected->config["kind"]=="model";
        const auto suffix=model?QFileInfo(selected->config["path"].toString()).suffix().toLower():QString();
        const bool supported=model && (suffix=="glb" || suffix=="gltf") && ASSET_PREVIEW_HAS_INSPECTION &&
            QFileInfo::exists(preview::backendModulePath("inspection"));
        const bool inspected=model && service->inspectionId==service->selected;
        const QSignalBlocker blocker(inspectionMode);
        inspectionMode->setVisible(model && !overviewVisible());
        inspectionMode->setEnabled(supported || inspected);
        auto* choices=qobject_cast<QStandardItemModel*>(inspectionMode->model());
        choices->item(1)->setEnabled(supported); choices->item(2)->setEnabled(supported);
        inspectionMode->setToolTip(supported?"Preview: ordinary view · Part mode: select, hide and isolate · Cut mode: X/Y/Z sections":
            "Part and cut modes require a GLB/glTF model and the optional inspection backend");
        inspectionMode->setCurrentIndex(inspected?(selected->inspectionTool=="cuts"?2:1):0);
    }
    {
        QSignalBlocker blocker(syncButton);
        const auto source=service->entries.value(service->selected);
        const bool image=source && source->config["kind"]=="image";
        syncButton->setText(width()<760?"Sync":image?"Sync pan / zoom":"Sync camera");
        syncButton->setToolTip(image?"Link pan, zoom and Fit in both comparison images":"Link orbit, pan and zoom in both comparison views");
        syncButton->setVisible(!service->comparison.isEmpty()); syncButton->setChecked(service->cameraSync);
    }
    layoutChrome();
    if(overviewLayout && !step && !library->isHidden())refreshLibrary();
    if (projectLayout && service->inspectionId.isEmpty() && service->comparison.isEmpty() && !isolatesPreview()) {
        previous->setEnabled(false); next->setEnabled(false); return;
    }
    if(galleryLayoutActive && !service->backgroundPublication) overview->select(service->selected,true);
    if (service->layout=="overview" && overviewVisible()) {
        previous->setEnabled(false); next->setEnabled(false); updateOverviewCount(); return;
    }
    if (!service->comparison.isEmpty()) { previous->setEnabled(false); next->setEnabled(false); position->setText("Compare"); return; }
    if (!service->inspectionId.isEmpty()) {
        previous->setEnabled(false); next->setEnabled(false); density->setEnabled(false);
        position->setText("Inspect 3D"); return;
    }
    position->setText(n==0?"0 / 0":(service->layout=="single" || galleryLayoutActive)?(raw<0?QString("— / %1").arg(n):QString("%1 / %2").arg(i+1).arg(n)):QString("%1–%2 / %3").arg((i/count)*count+1).arg(std::min((i/count+1)*count,n)).arg(n));
}
void PreviewWindow::updateOverviewCount() {
    const QString label=overview->searching()?"%1 found":service->overviewUnviewedOnly?"%1 new":service->overviewIncomingOnly?"%1 incoming":"%1 open";
    const auto count=overview->itemCount();
    position->setText(label.arg(count));
    libraryCount->setText(overview->searching()?QString("%1 found").arg(count):QString::number(count));
    libraryCount->setToolTip("Number of visible results, including collections");
    if(libraryTitle->isVisible() && overviewVisible())layoutChrome();
}
void PreviewWindow::switchInspectionMode(int index) {
    const auto entry=service->entries.value(service->selected);
    if (!entry || entry->config["kind"]!="model") return;
    if (!commitInspectionControls()) { navigation(); return; }
    const auto previous=entry->inspectionTool;
    if (index>0) entry->inspectionTool=index==2?"cuts":"parts";
    if (index==0 || service->inspectionId!=service->selected) {
        const auto result=service->request({{"method","inspect"},{"id",service->selected},{"action",index==0?"close":"open"}});
        if (!result["ok"].toBool()) { entry->inspectionTool=previous; reportError(result["error"].toString()); }
    }
    refreshInspection(); navigation();
}
QStringList PreviewWindow::prepareProjects() {
    QJsonArray rows;
    for (const auto& value:service->projectRows()) {
        const auto id=value.toObject()["id"].toString();
        bool container=false;
        for(const auto& metadata:service->projects)if(metadata.toObject()["parent"]==id && !id.isEmpty()) { container=true; break; }
        if(container && value.toObject()["entries"].toArray().isEmpty())continue;
        if(service->matchesProject(id,service->projectFilterId))rows.append(value);
    }
    projectGrid->show(); projectGrid->setProjects(rows,service->projectGridSize);
    return projectGrid->visibleIds();
}
void PreviewWindow::arrange(const QStringList& ids,bool step) {
    const int inset=0;
    previewBody->layout()->setContentsMargins(inset,inset,inset,inset);
    grid->setSpacing(3);
    for(const auto& id:ids) {
        const auto e=service->entries.value(id);
        if(e && e->view && e->card && e->config["kind"]=="image")
            static_cast<PreviewCard*>(e->card)->setImageInfo(service->comparison.isEmpty() &&
                (service->layout=="single" || service->layout=="gallery"),e->view->metrics());
    }
    const bool showProjects=service->layout=="projects" && service->inspectionId.isEmpty() && service->comparison.isEmpty() && !isolatesPreview();
    projectGrid->setVisible(showProjects);
    const bool showGallery=service->layout=="gallery" && service->inspectionId.isEmpty() && service->comparison.isEmpty() && !isolatesPreview();
    const bool showOverview=service->layout=="overview" && service->inspectionId.isEmpty() && service->comparison.isEmpty();
    QWidget* page=showGallery?static_cast<QWidget*>(gallerySplitter):showOverview?overview:nullptr;
    // A background send changes the model, but usually leaves the page mounted.
    const bool mounted=page && grid->count()==1 && grid->itemAt(0)->widget()==page;
    if(!mounted) {
        while(auto* item=grid->takeAt(0)) {
            if(item->widget() && item->widget()->property("empty").toBool())delete item->widget();
            delete item;
        }
        for(int i=0;i<4;++i) { grid->setRowStretch(i,0); grid->setColumnStretch(i,0); }
    }
    gallerySplitter->setVisible(showGallery);
    if(showGallery && projectTools->parentWidget()!=galleryShelf) {
        static_cast<QVBoxLayout*>(galleryShelf->layout())->insertWidget(0,projectTools);
    } else if(!showGallery && projectTools->parentWidget()!=previewBody) {
        static_cast<QVBoxLayout*>(previewBody->layout())->insertWidget(0,projectTools);
    }
    while(auto* item=galleryLayout->takeAt(0)) { if(item->widget() && item->widget()->property("empty").toBool())delete item->widget(); delete item; }
    if(showGallery && overview->parentWidget()!=galleryShelf) {
        overview->setParent(galleryShelf); overview->setMinimumWidth(140);
        static_cast<QVBoxLayout*>(galleryShelf->layout())->addWidget(overview,1);
        gallerySplitter->setStretchFactor(0,0); gallerySplitter->setStretchFactor(1,1);
        const int sidebar=std::clamp(width()/5,192,270);
        gallerySplitter->setSizes({sidebar,std::max(240,width()-sidebar-20)});
    } else if(!showGallery && overview->parentWidget()!=canvas) {
        overview->setParent(canvas); overview->setMinimumWidth(0);
    }
    overview->setCompact(showGallery);
    const bool enteringOverview=showOverview && overviewSearch->isHidden();
    const bool leavingOverview=!showOverview && !overviewSearch->isHidden();
    const auto returningSearch=enteringOverview?std::exchange(overviewSearchReturn,std::nullopt):std::nullopt;
    overviewSearch->setVisible(showOverview);
    findOverview->setEnabled(showOverview);
    // Keep the search and grid scroll anchor intact during a visit to a result.
    // Gallery shares the grid, so switching layouts ends the return path.
    if (!showOverview && (service->layout!="single" || !overviewSearchReturn)) {
        overviewSearchReturn.reset();
        overviewSearch->clear();
    }
    overview->setVisible(showOverview || showGallery);
    if (showOverview || showGallery) {
        if(!mounted)layoutChrome();
        if (!step || !showGallery || !mounted) {
            QList<OverviewGrid::Item> items;
            for (const auto& id:service->overviewOrder()) {
                const auto& c=service->entries[id]->config; const auto project=c.value("project").toString();
                items.append({id,c["label"].toString(),c["path"].toString(),c["kind"].toString(),project,
                    project.isEmpty()?"Ungrouped":service->projects.value(project).toObject()["label"].toString(),
                    service->projects.value(project).toObject()["parent"].toString(),
                    service->projects.value(service->projects.value(project).toObject()["parent"].toString()).toObject()["label"].toString(),
                    c.value("viewed").toBool()});
            }
            const bool editingQuery=overviewSearch->hasFocus() && overview->searching();
            const auto target=returningSearch?returningSearch->resultId:editingQuery?QString():service->selected;
            overview->setItems(std::move(items),target,service->groupByProject,
                               showOverview && service->overviewUnviewedOnly,
                               service->overviewIncomingOnly,showOverview && service->projectFilterId.isEmpty());
        }
        if(!mounted) { grid->addWidget(page,0,0); grid->setRowStretch(0,1); grid->setColumnStretch(0,1); }
        if(showGallery) {
            if(!mounted && !service->backgroundPublication && !terminalFocus())overview->setFocus(Qt::OtherFocusReason);
            for(const auto& id:ids) {
                auto* card=service->entries[id]->card;
                if(card->parentWidget()!=galleryBody)card->setParent(galleryBody);
                static_cast<PreviewCard*>(card)->setFullscreen(isFullScreen());
                galleryLayout->addWidget(card); card->show();
            }
            if(ids.isEmpty()) { auto* empty=new QLabel(service->overviewIncomingOnly && service->overviewOrder().isEmpty()?"No incoming previews":"Select a preview",galleryBody); empty->setProperty("empty",true); empty->setAlignment(Qt::AlignCenter); galleryLayout->addWidget(empty); }
        } else if (enteringOverview) {
            if(returningSearch) {
                workspace->layout()->activate(); previewBody->layout()->activate();
                overview->verticalScrollBar()->setValue(returningSearch->scroll);
            }
            QWidget* focus=returningSearch && !returningSearch->focusSearch?static_cast<QWidget*>(overview):overviewSearch;
            focus->setFocus(Qt::OtherFocusReason);
        }
        else if (!service->backgroundPublication && !overviewSearch->hasFocus() && !unviewedOnly->hasFocus() && !incomingOnly->hasFocus() && !terminalFocus()) overview->setFocus(Qt::OtherFocusReason);
    } else if (showProjects) {
        grid->addWidget(projectGrid,0,0); grid->setRowStretch(0,1); grid->setColumnStretch(0,1);
        for (const auto& id:ids) {
            auto* card=static_cast<PreviewCard*>(service->entries[id]->card); card->setFullscreen(isFullScreen()); projectGrid->attach(id,card);
        }
    } else if (ids.isEmpty()) {
        auto* empty=new QLabel("Watch your work take shape\n\nAdd or drop an image, audio track, video, model, or exported material.\nPreviews refresh when the files are saved.");
        empty->setProperty("empty",true); empty->setAlignment(Qt::AlignCenter); empty->setWordWrap(true);
        grid->addWidget(empty,0,0); grid->setRowStretch(0,1); grid->setColumnStretch(0,1);
    } else {
        for (int i=0;i<ids.size();++i) { const int cols=isolatesPreview()?1:!service->comparison.isEmpty()?2:service->layout=="grid"?std::min(service->gridSize,int(ids.size())):1;
            auto* card=service->entries[ids[i]]->card;
            if (card->parentWidget()!=canvas) card->setParent(canvas);
            card->show();
            static_cast<PreviewCard*>(card)->setFullscreen(isFullScreen());
            grid->addWidget(service->entries[ids[i]]->card,i/cols,i%cols); grid->setRowStretch(i/cols,1); grid->setColumnStretch(i%cols,1); }
    }
    // Hiding search moves focus to the first layout button. Space should play the new track.
    if (leavingOverview && service->layout=="single" && !service->backgroundPublication && !terminalFocus()) {
        const auto entry=service->entries.value(service->selected);
        if (entry && entry->surface && playbackKind(entry->config["kind"].toString()))
            entry->surface->setFocus(Qt::OtherFocusReason);
    }
    if (!feedback->currentMessage().isEmpty()) feedback->sync();
    if (fullscreenNotice->isVisible()) fullscreenNotice->raise();
}
void PreviewWindow::createCard(Entry& e,QFrame* retained) {
    const QString id=e.config["id"].toString();
    e.publicationValid=false; e.publishedOutputs={};
    e.pendingOutputs=service->outputStamps(e);
    const auto kind=e.config["kind"].toString();
    const bool native=playbackKind(kind) || kind=="model" || kind=="material";
    QWidget* parent=service->layout=="gallery" && service->inspectionId.isEmpty() && service->comparison.isEmpty() && !isolatesPreview()?galleryBody:canvas;
    if(service->layout=="projects" && service->inspectionId.isEmpty() && service->comparison.isEmpty() && !isolatesPreview())
        if(auto* pane=projectGrid->cardParent(id)) {
            parent=pane;
            // Establish the pane boundary before native overlays choose their
            // platform parent; the GL surface is constructed later. Raster-only
            // panes keep their normal backing store and input routing.
            if(native) pane->setAttribute(Qt::WA_NativeWindow);
        }
    auto* card=retained?static_cast<PreviewCard*>(retained):
        new PreviewCard(parent,e.config["label"].toString(),e.config["path"].toString(),kind,native);
    e.card=card; e.statusLabel=card->footer; e.optionsButton=card->options;
    service->status(e,e.status);
    QWidget* widget=nullptr;
    if (e.config["kind"].toString()=="image") {
        auto* image=retained?card->retargetImage(e.config["label"].toString(),e.config["path"].toString(),
            service->cache.peekThumbnail(service->thumbnailKey(e))):new ImageView(e.card);
        e.view=image; widget=image;
        image->loaded=[this,id](bool ok,QString error) {
            const auto entry=service->entries.value(id); if (!entry || !entry->active) return;
            if (ok) {
                ++entry->token; entry->retries=0; ++entry->revisions; service->recordPublication(*entry);
            } else {
                entry->publicationValid=false; entry->pendingOutputs={};
                if (++entry->retries<=3) {
                    const auto token=entry->token;
                    QTimer::singleShot(200*(1<<entry->retries),service,[this,id,token] {
                        const auto e=service->entries.value(id); if (e && e->active && e->view && !e->view->loading() && e->token==token && !e->status.startsWith("Generator failed") && !e->status.startsWith("Generator timed out")) service->reload(id);
                    });
                }
            }
            const bool building=entry->process && entry->process->state()!=QProcess::NotRunning;
            if(!entry->status.startsWith("Generator failed") && !entry->status.startsWith("Generator timed out")) service->status(*entry,ok?(building?"Building · preview updated":"Live · image ready"):(building?"Building · waiting · ":"Waiting · ")+error);
            if(id==service->selected)refreshViewActions();
            if (service->inspectionId==id) service->inspectionEvent(id);
        };
    }
    else if(e.config["kind"]=="file") {
        auto* file=new FileView(e.card); e.view=file; widget=file;
        file->setCardWidgets(card->actionBar(),card->footer);
        file->playbackSettingsRequested=[this,id](QJsonObject patch) {
            const auto result=service->request({{"method","settings"},{"id",id},{"settings",patch}});
            if(!result["ok"].toBool()) reportError(result["error"].toString());
        };
    }
    else if(e.config["kind"]=="selection") {
        auto* selection=new SelectionView(e.card); e.view=selection; widget=selection;
        selection->setCardWidgets(card->actionBar(),card->footer);
        selection->modelDemandChanged=[this] { scheduleThumbnailPreparation(); };
        selection->openPreview=[this,id](QString path,QString title) {
            QTimer::singleShot(0,this,[this,id,path=std::move(path),title=std::move(title)] {
                const auto origin=service->entries.value(id);
                if (!origin || !origin->active) return;
                if (!QFileInfo(path).isFile()) { reportError("Preview file is unavailable"); return; }
                const auto project=origin->config["project"].toString();
                const QString kind=Selection::isImagePath(path)?"image":"model";
                const auto matching=std::find_if(service->order.begin(),service->order.end(),[&](const QString& candidate) {
                    const auto& config=service->entries.value(candidate)->config;
                    return config["path"]==path && config["project"].toString()==project && config["kind"]==kind;
                });
                QString target;
                if (matching!=service->order.end()) target=*matching;
                else {
                    QJsonObject config{{"path",path},{"kind",kind},{"label",title+(kind=="image"?" · image":"")},{"project",project}};
                    const auto added=service->request({{"method","add"},{"entry",config},{"make_current",false}});
                    if (!added["ok"].toBool()) { reportError(added["error"].toString()); return; }
                    target=added["id"].toString();
                }
                const auto result=service->request({{"method","select"},{"id",target}});
                if (!result["ok"].toBool()) reportError(result["error"].toString());
            });
        };
    }
    else if(e.config["kind"]=="graph") { auto* graph=new MaterialGraphView(e.card); e.view=graph; widget=graph; }
    else {
        const auto kind=e.config["kind"].toString();
        const bool media=playbackKind(kind);
        const bool asynchronous=media || !(service->inspectionId==id && e.config.value("inspection").toObject()["enabled"].toBool());
        auto loaded=[this,id,media,asynchronous,kind](bool ok,QString error) {
            const auto e=service->entries.value(id); if (!e || !e->active) return;
            if (ok) { ++e->token; e->retries=0; service->recordPublication(*e); }
            else { e->publicationValid=false; e->pendingOutputs={}; }
            if (asynchronous) {
                if (ok) { ++e->revisions; e->retries=0; }
                else if (++e->retries<=3) {
                    const auto token=e->token;
                    QTimer::singleShot(200*(1<<e->retries),service,[this,id,token] {
                        const auto e=service->entries.value(id); if (e && e->active && e->view && !e->view->loading() && e->token==token && !e->status.startsWith("Generator failed") && !e->status.startsWith("Generator timed out")) service->reload(id);
                    });
                }
            }
            if (e->process && e->process->state()!=QProcess::NotRunning) { service->status(*e,e->status); return; }
            if(!e->status.startsWith("Generator failed") && !e->status.startsWith("Generator timed out")) service->status(*e,ok?(media?"Live · "+kind+" ready":"Live · model ready"):"Waiting · "+error);
            navigation();
            if (service->inspectionId==id) service->inspectionEvent(id);
            if (ok && !media && !service->comparison.isEmpty() && !service->syncingCamera) {
                service->syncCamera(service->selected);
                try { service->save(); } catch (const std::exception& error) { reportError(QString::fromUtf8(error.what())); }
            }
        };
        try {
            if (!preview::supportsKind(kind)) throw std::runtime_error("This preview requires the full desktop build");
            ModelHandle handle{};
            auto cameraChanged=[this,id](const QJsonObject& state,bool persist) { service->inspectionChanged(id,state,persist); };
            if (media) handle=createMedia(e.config,e.card,std::move(loaded),[this,id](QJsonObject patch) {
                service->request({{"method","settings"},{"id",id},{"settings",patch}});
            });
            else if (service->inspectionId==id && e.config.value("inspection").toObject()["enabled"].toBool()) {
                const auto config=inspectionConfig(e);
                handle=createInspection(config,e.card,std::move(loaded),cameraChanged,[this,id](const QJsonObject&) { service->inspectionEvent(id); });
            } else handle=createModel(e.config,e.card,std::move(loaded),cameraChanged);
            e.view=handle.view; widget=handle.surface;
        } catch (const std::exception& error) {
            e.status=QString(media?"Playback backend unavailable · ":"3D backend unavailable · ")+QString::fromUtf8(error.what());
            qWarning("%s",qPrintable(e.status));
            service->status(e,e.status);
            auto* message=new QLabel("This preview needs the full desktop build with compatible renderer modules.",e.card);
            message->setWordWrap(true); message->setAlignment(Qt::AlignCenter); widget=message;
        }
    }
    e.surface=widget;
    widget->setAcceptDrops(true);
    if (e.view) {
        e.view->cache=&service->cache;
        e.view->loadingChanged=[this,id] {
            const auto entry=service->entries.value(id);
            if(entry && entry->active && entry->view && entry->view->loading()) service->status(*entry,"Loading · "+entry->config["kind"].toString());
        };
        e.view->activated=[this,id] { selectCard(id); };
        e.view->inspectionChanged=[this,id](const QJsonObject& state,bool persist) { service->inspectionChanged(id,state,persist); };
        if (card->playback || card->animation) e.view->playbackChanged=[this,id] {
            const auto entry=service->entries.value(id);
            if (entry && entry->active && entry->card && entry->view) {
                auto* target=static_cast<PreviewCard*>(entry->card);
                const auto metrics=entry->view->metrics(),settings=entry->config["settings"].toObject();
                if (target->playback) target->setPlayback(settings,metrics,entry->view->audioWaveform());
                target->setAnimation(settings,metrics);
            }
        };
        e.view->playbackSettingsRequested=[this,id](QJsonObject settings) {
            const auto result=service->request({{"method","settings"},{"id",id},{"settings",settings}});
            if (!result["ok"].toBool()) reportError(result["error"].toString());
        };
    }
    if (card->animation) {
        card->animation->stepRequested=[this,id](int direction) {
            const auto result=service->request({{"method","animation_step"},{"id",id},{"direction",direction}});
            if(!result["ok"].toBool())reportError(result["error"].toString());
        };
        card->animation->settingsRequested=[this,id](QJsonObject settings) {
            const auto result=service->request({{"method","settings"},{"id",id},{"settings",settings}});
            if (!result["ok"].toBool()) {
                reportError(result["error"].toString());
                const auto entry=service->entries.value(id); if (entry) service->status(*entry,entry->status);
            }
        };
        card->animation->seekRequested=[this,id](double seconds) {
            const auto result=service->request({{"method","seek"},{"id",id},{"seconds",seconds}});
            if (!result["ok"].toBool()) reportError(result["error"].toString());
        };
    }
    if (card->playback) {
        card->playback->setFullscreen(isFullScreen());
        card->playback->fullscreenRequested=[this,id] { selectCard(id); toggleFullscreen(true); };
        card->playback->settingsRequested=[this,id](QJsonObject settings) {
            const auto result=service->request({{"method","settings"},{"id",id},{"settings",settings}});
            if (!result["ok"].toBool()) {
                reportError(result["error"].toString());
                const auto entry=service->entries.value(id); if (entry) service->status(*entry,entry->status);
            }
        };
        card->playback->seekRequested=[this,id](double seconds) {
            const auto result=service->request({{"method","seek"},{"id",id},{"seconds",seconds}});
            if (!result["ok"].toBool()) reportError(result["error"].toString());
        };
    }
    for (auto* object:card->findChildren<QWidget*>()) {
        object->setMouseTracking(true);
        object->setProperty("previewId",id);
        if (card->playback && card->playback->isAncestorOf(object))
            if (auto* video=dynamic_cast<QObject*>(e.view)) object->installEventFilter(video);
        object->installEventFilter(this);
    }
    // Embedded OpenGL windows receive their own enter/move events, bypassing
    // the widget container. Route those through the same hover target path.
    if (auto* object=dynamic_cast<QObject*>(e.view)) {
        object->setProperty("previewId",id); object->installEventFilter(this);
    }
    card->setMouseTracking(true);
    card->setProperty("previewId",id); card->installEventFilter(this);
    if (!retained) card->setSurface(widget,qobject_cast<QWindow*>(dynamic_cast<QObject*>(e.view)));
    widget->setToolTip(e.config["kind"]=="video"?"Space to pause · double click for full screen · F11 full screen · Esc exit · Shift+Left / Right seek · Home restart · M mute":
        e.config["kind"]=="audio"?"Space / double click to pause · Shift+Left / Right seek · Home restart · M mute":
        e.config["kind"].toString()=="image"?"Scroll to zoom · drag to pan · double click to fit":
        e.config["kind"]=="graph"?"Click a node to inspect · double click or + to expand · Ctrl+scroll to zoom":
        e.config["kind"]=="selection"?"Accept or deny individual options · click a selected decision again to clear it":
        e.config["kind"]=="file"?"Ctrl+F find · F3 next match · Shift+F3 previous match · Ctrl+Shift+Space full context":"Drag to orbit · right / middle drag to pan · scroll to zoom · double click to fit · 5 perspective / orthographic · E edges / lines · M triangle count");
    if (e.config.contains("toggle_with"))
        widget->setToolTip(widget->toolTip()+" · T to toggle paired image in Single view");
    card->selectBox->setChecked(marked.contains(id));
    if (retained) return;
    connect(card->fit,&QToolButton::clicked,this,[this,card] {
        const auto id=card->property("previewId").toString();
        const auto e=service->entries.value(id); if (!e || !e->view) return;
        e->view->fit();
    });
    connect(card->options,&QToolButton::clicked,this,[this,card] { options(card->property("previewId").toString()); });
    connect(card->reset,&QToolButton::clicked,this,[this,card] {
        const auto id=card->property("previewId").toString();
        const auto entry=service->entries.value(id); if (entry && entry->view) entry->view->resetView();
    });
    connect(card->remove,&QToolButton::clicked,this,[this,card] { service->request({{"method","remove"},{"id",card->property("previewId").toString()}}); });
    connect(card->selectBox,&QCheckBox::clicked,this,[this,card] { markCard(card->property("previewId").toString(),QGuiApplication::keyboardModifiers()); });
}
void PreviewWindow::removeCard(Entry& e) {
    auto* card=std::exchange(e.card,nullptr);
    if (!card) return;
    // Native child destruction can synchronously send synthetic mouse/focus
    // events. Detach the published UI before any child can be destroyed.
    e.view=nullptr; e.surface=nullptr; e.statusLabel=nullptr; e.optionsButton=nullptr;
    grid->removeWidget(card); delete card;
}
bool PreviewWindow::overviewVisible() const { return overview && overview->isVisible() && !isMinimized(); }
QStringList PreviewWindow::overviewIds() const { return overviewVisible()?overview->visibleIds():QStringList{}; }
void PreviewWindow::refreshOverview(bool reset) {
    if (!overview) return;
    for (const auto& id:thumbnailWatchIds()) if (const auto e=thumbnailEntry(id)) {
        e->thumbnailSource.clear(); service->thumbnailKey(*e);
    }
    if (reset) overview->invalidate(); else overview->refresh();
}
QStringList PreviewWindow::thumbnailWatchIds() const {
    auto ids=overviewIds();
    if (overview) ids.append(overview->workingIds());
    ids.append(inlineModels.keys());
    ids.removeDuplicates();
    return ids;
}
std::shared_ptr<Entry> PreviewWindow::thumbnailEntry(const QString& id) const {
    const auto model=inlineModels.constFind(id);
    return model==inlineModels.cend()?service->entries.value(id):model->entry;
}
void PreviewWindow::scheduleThumbnailPreparation() {
    if(thumbnailPrepareScheduled)return;
    thumbnailPrepareScheduled=true;
    QTimer::singleShot(0,this,[this] {
        thumbnailPrepareScheduled=false; prepareThumbnails();
        if(service->layout=="projects") {
            if(overview->backgroundAllowed())service->preloadReturnTarget();
            else service->preloader.target();
        }
    });
}
void PreviewWindow::prepareThumbnails() {
    if(!overview)return;
    const bool enabled=isVisible() && !isMinimized();
    bool ready=enabled && !service->activationScheduled && !thumbnailInputQuiet.isActive();
    QSet<QString> active; QStringList nearby,models;
    QHash<QString,InlineModel> nextModels;
    for(const auto& id:service->order) {
        const auto entry=service->entries.value(id);
        if(!entry->active)continue;
        if (enabled && entry->view && entry->config["kind"]=="selection") {
            auto* selection=static_cast<SelectionView*>(entry->view);
            const auto paths=selection->isVisible()?selection->visibleModels():QStringList{};
            for (const auto& path:paths) {
                if (!nextModels.contains(path)) {
                    auto model=inlineModels.value(path);
                    if (!model.entry) {
                        model.entry=std::make_shared<Entry>();
                        model.entry->config={{"path",path},{"kind","model"},{"selection_thumbnail",true}};
                    }
                    nextModels.insert(path,std::move(model));
                    models.append(path);
                }
                const auto& key=nextModels[path].key;
                if (!key.isEmpty()) {
                    const auto image=service->cache.peekThumbnail(key);
                    if (!image.isNull()) selection->setModelThumbnail(path,image);
                }
            }
        }
        if(entry->config["kind"]!="file" && entry->config["kind"]!="video")active.insert(id);
        if((service->layout=="gallery" || comparisonPicker) && entry->config["kind"]=="image" && entry->view && !entry->view->loading() && entry->publicationValid) {
            const auto key=service->thumbnailKey(*entry);
            if(!key.isEmpty() && service->cache.peekThumbnail(key).isNull()) {
                service->rememberThumbnail(*entry);
                if(!service->cache.peekThumbnail(key).isNull())overview->refresh();
            }
        }
        ready &= !entry->view || !entry->view->loading();
        ready &= !entry->process || entry->process->state()==QProcess::NotRunning;
        const auto members=service->membersByProject.value(entry->config.value("project").toString());
        const int at=members.indexOf(id);
        if(at+1<members.size())nearby.append(members[at+1]);
        if(at>0)nearby.append(members[at-1]);
    }
    const bool changedModels=inlineModels.size()!=nextModels.size() ||
        std::any_of(models.cbegin(),models.cend(),[this](const QString& path) { return !inlineModels.contains(path); });
    inlineModels=std::move(nextModels);
    overview->warmItems(service->sources,std::move(nearby),std::move(active),ready,enabled,std::move(models));
    if (changedModels) service->watchers();
}
void PreviewWindow::selectCard(const QString& id) {
    if (id==service->selected || !service->entries.contains(id)) return;
    const auto result=service->request({{"method","select"},{"id",id}});
    if (!result["ok"].toBool()) reportError(result["error"].toString());
}
void PreviewWindow::markCard(const QString& id,Qt::KeyboardModifiers modifiers) {
    if (!service->entries.contains(id)) return;
    QStringList rangeOrder=overviewVisible()?overview->itemIds():service->order;
    if (projectGrid->isVisible()) {
        rangeOrder.clear();
        for (const auto& value:projectGrid->describe(this)["panes"].toArray()) {
            const auto current=value.toObject()["current"].toString(); if (!current.isEmpty()) rangeOrder.append(current);
        }
    }
    if (modifiers & Qt::ShiftModifier) {
        int anchor=rangeOrder.indexOf(markAnchor);
        if (anchor<0) { markAnchor=service->selected; anchor=rangeOrder.indexOf(markAnchor); }
        const int at=rangeOrder.indexOf(id);
        if (anchor<0) { markAnchor=id; anchor=at; }
        if (!(modifiers & Qt::ControlModifier)) marked.clear();
        for (int i=std::min(anchor,at);i<=std::max(anchor,at);++i) marked.insert(rangeOrder[i]);
    } else {
        if (marked.contains(id)) marked.remove(id); else marked.insert(id);
        markAnchor=id;
    }
    refreshMarked();
}
void PreviewWindow::refreshMarked() {
    for (auto it=marked.begin();it!=marked.end();) {
        if (!service->entries.contains(*it)) it=marked.erase(it); else ++it;
    }
    if (!service->entries.contains(markAnchor)) markAnchor.clear();
    for (auto it=service->entries.cbegin();it!=service->entries.cend();++it) {
        auto* card=static_cast<PreviewCard*>(it.value()->card);
        if(!card)continue;
        const auto& id=it.key();
        card->setSelected(id==service->selected);
        auto* box=card->selectBox;
        const QSignalBlocker blocker(box); box->setChecked(marked.contains(id));
    }
    overview->setMarked(marked);
    closeSelectedAction->setEnabled(!marked.isEmpty());
    closeAllButton->setText(marked.isEmpty()?"Close All":width()<780?QString("Close (%1)").arg(marked.size()):QString("Close selected (%1)").arg(marked.size()));
    closeAllButton->setAccessibleName(closeAllButton->text());
    closeAllButton->setToolTip(marked.isEmpty()?"Close all previews and stop their generators; keep files and remembered settings":
        "Close selected previews and stop their generators; keep files and remembered settings");
    const bool changing=closeAllButton->isHidden()!=marked.isEmpty();
    closeAllButton->setVisible(!marked.isEmpty());
    if(changing)layoutChrome();
}
void PreviewWindow::closeMarked() {
    QJsonArray ids;
    for (const auto& id:service->order) if (marked.contains(id)) ids.append(id);
    if (ids.isEmpty()) return;
    const auto result=service->request({{"method","remove_many"},{"ids",ids}});
    if (!result["ok"].toBool()) reportError(result["error"].toString());
}
void PreviewWindow::hoverCard(const QString& id,const QPoint& position,bool explicitInput) {
    if (!isActiveWindow() || QApplication::activePopupWidget() || QApplication::activeModalWidget() ||
        QGuiApplication::mouseButtons()!=Qt::NoButton) return;
    // Hover is only a navigation hint. Keep typing in Find (and other text
    // fields) uninterrupted until an explicit click, scroll or selection.
    if (!explicitInput && qobject_cast<QLineEdit*>(QApplication::focusWidget())) return;
    const auto entry=service->entries.value(id);
    if (!entry || !entry->active || !entry->surface || !entry->surface->isVisible()) return;
    // Layout/mask changes can send Enter without pointer movement. Retain
    // explicit targeting and keyboard focus inside this card in that case.
    if (!explicitInput && position==hoverPosition) {
        if (id!=service->selected) return;
        auto* focused=QApplication::focusWidget();
        if (focused && focused!=entry->surface && entry->card->isAncestorOf(focused)) return;
    }
    selectCard(id);
    hoverPosition=position;
    // Playback keys are handled by the native video surface. Move keyboard
    // focus as well as the menu target so a previously focused video cannot
    // consume another preview's M shortcut.
    if (service->selected==id) entry->surface->setFocus(Qt::MouseFocusReason);
}
void PreviewWindow::keyPressEvent(QKeyEvent* event) {
    // The first file can open with focus still on window chrome. Give a
    // focused child (including a different file in a grid) first refusal.
    if (event->matches(QKeySequence::Find) && !terminalFocus()) {
        const auto entry=service->entries.value(service->selected);
        if (entry && entry->active) {
            if (auto* file=dynamic_cast<FileView*>(entry->view)) {
                file->focusFind();
                event->accept();
                return;
            }
        }
    }
    QMainWindow::keyPressEvent(event);
}
bool PreviewWindow::eventFilter(QObject* object,QEvent* event) {
    if(object==workspace && event->type()==QEvent::Resize && menuButton)layoutChrome();
    // Enter in the field opens the first result, even after browsing other tiles.
    if (object==overviewSearch && event->type()==QEvent::FocusIn && overview->searching())
        overview->select(overview->firstId(),true);
    if (object==overviewSearch && event->type()==QEvent::KeyPress) {
        auto* key=static_cast<QKeyEvent*>(event);
        if (key->key()==Qt::Key_Tab && key->modifiers()==Qt::NoModifier && overview->searching() && overview->itemCount()) {
            overview->select(overview->firstId(),true);
            overview->setFocus(Qt::TabFocusReason);
            return true;
        }
        // With an empty field the original Overview navigation keys still browse tiles.
        if (overviewSearch->text().isEmpty() && key->modifiers()==Qt::NoModifier &&
            (key->key()==Qt::Key_Left || key->key()==Qt::Key_Right || key->key()==Qt::Key_Up ||
             key->key()==Qt::Key_Down || key->key()==Qt::Key_Home || key->key()==Qt::Key_End)) {
            overview->setFocus(Qt::ShortcutFocusReason);
            QCoreApplication::sendEvent(overview,key);
            return true;
        }
    }
    if(object==explorer && event->type()==QEvent::ShortcutOverride) {
        const auto* key=static_cast<QKeyEvent*>(event);
        if(key->modifiers()==Qt::NoModifier && (key->key()==Qt::Key_Left || key->key()==Qt::Key_Right ||
            key->key()==Qt::Key_Home || key->key()==Qt::Key_End || key->key()==Qt::Key_Space)) {
            event->accept(); return true;
        }
    }
    if (object==codexDock && event->type()==QEvent::Resize && !resizingCodex && !codexResizePending &&
        codexDock->isVisible() && (QGuiApplication::mouseButtons() & Qt::LeftButton)) {
        // Only an explicit splitter drag updates the preference. Window
        // resizing applies the same fraction and cannot overwrite it.
        codexFraction=std::clamp(double(codexDock->width())/std::max(1,width()),.15,.85);
    }
    const auto id=object->property("previewId").toString();
    if (!id.isEmpty()) {
        const auto entry=service->entries.value(id);
        if (!entry || !entry->active || !entry->card) return QMainWindow::eventFilter(object,event);
        if (event->type()==QEvent::DragEnter || event->type()==QEvent::DragMove) {
            acceptFileDrag(static_cast<QDragMoveEvent*>(event)); return true;
        }
        if (event->type()==QEvent::Drop) {
            dropEvent(static_cast<QDropEvent*>(event));
            return true;
        }
        static_cast<PreviewCard*>(entry->card)->inputActivity(object,event);
        const bool animated=event->type()==QEvent::KeyPress && entry->config["kind"]=="model" && entry->view &&
            !entry->view->metrics()["animations"].toArray().isEmpty();
        const bool nativeInput=object==entry->surface || object==dynamic_cast<QObject*>(entry->view);
        if(nativeInput && (event->type()==QEvent::Wheel || event->type()==QEvent::MouseButtonPress ||
            (event->type()==QEvent::MouseMove && static_cast<QMouseEvent*>(event)->buttons()!=Qt::NoButton))) {
            const bool wasQuiet=!thumbnailInputQuiet.isActive();
            thumbnailInputQuiet.start(250);
            if(wasQuiet)scheduleThumbnailPreparation();
        }
        if ((event->type()==QEvent::MouseButtonPress || event->type()==QEvent::MouseButtonDblClick) && (nativeInput || object==entry->card)) {
            const auto* mouse=static_cast<QMouseEvent*>(event);
            if (mouse->button()==Qt::LeftButton && (mouse->modifiers() & (Qt::ControlModifier|Qt::ShiftModifier))) {
                // QWindow delivers the second press and then a companion
                // double-click event; QWidget replaces the second press.
                // Apply modified selection once per physical native press.
                const auto previous=object->property("previewMarkedPressStamp");
                if(event->type()==QEvent::MouseButtonDblClick && qobject_cast<QWindow*>(object) &&
                    previous.isValid() && previous.toULongLong()==mouse->timestamp())return true;
                if(event->type()==QEvent::MouseButtonPress)object->setProperty("previewMarkedPressStamp",qulonglong(mouse->timestamp()));
                markCard(id,mouse->modifiers()); return true;
            }
        }
        auto* animationBar=static_cast<PreviewCard*>(entry->card)->animation;
        auto* slider=qobject_cast<QSlider*>(object);
        const bool animationTimeline=animated && slider && animationBar && animationBar->isAncestorOf(slider);
        if (animated && (nativeInput || animationTimeline)) {
            auto* key=static_cast<QKeyEvent*>(event);
            auto* bar=animationBar;
            auto* focused=QApplication::focusWidget();
            if (nativeInput && focused && bar->isAncestorOf(focused) && focused->isVisible()) {
                QCoreApplication::sendEvent(focused,event); return true;
            }
            const auto modifiers=key->modifiers();
            if (nativeInput && (key->key()==Qt::Key_Tab || key->key()==Qt::Key_Backtab) &&
                !(modifiers & (Qt::ControlModifier|Qt::AltModifier|Qt::MetaModifier))) {
                bar->focusPlayback(key->key()==Qt::Key_Backtab || bool(modifiers & Qt::ShiftModifier)); return true;
            }
            if ((key->key()==Qt::Key_Space || key->key()==Qt::Key_Home) && modifiers==Qt::NoModifier) {
                if (!key->isAutoRepeat()) {
                    if (key->key()==Qt::Key_Space) {
                        const bool paused=entry->view->metrics()["paused"].toBool(true);
                        service->request({{"method","settings"},{"id",id},{"settings",QJsonObject{{"paused",!paused}}}});
                    } else service->request({{"method","seek"},{"id",id},{"seconds",0}});
                }
                return true;
            }
            if ((key->key()==Qt::Key_Comma || key->key()==Qt::Key_Period) && modifiers==Qt::NoModifier) {
                service->request({{"method","animation_step"},{"id",id},{"direction",key->key()==Qt::Key_Comma?-1:1}}); return true;
            }
            if ((key->key()==Qt::Key_Left || key->key()==Qt::Key_Right) && modifiers==Qt::ShiftModifier) {
                const double at=entry->view->metrics()["position"].toDouble()+(key->key()==Qt::Key_Left?-5:5);
                service->request({{"method","seek"},{"id",id},{"seconds",std::max(0.0,at)}}); return true;
            }
        }
        if (entry && entry->config["kind"]=="video" && event->type()==QEvent::KeyPress &&
            (object==entry->surface || object==dynamic_cast<QObject*>(entry->view))) {
            // A native video repaint can receive keys while Qt retains focus
            // on a playback widget. Keep its native keyboard behavior intact.
            auto* focused=QApplication::focusWidget();
            auto* playback=static_cast<PreviewCard*>(entry->card)->playback;
            if (focused && playback->isAncestorOf(focused) && focused->isVisible()) {
                QCoreApplication::sendEvent(focused,event); return true;
            }
            const auto* key=static_cast<QKeyEvent*>(event);
            if ((key->key()==Qt::Key_Tab || key->key()==Qt::Key_Backtab) &&
                !(key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) {
                static_cast<PreviewCard*>(entry->card)->playback->focusPlayback(
                    key->key()==Qt::Key_Backtab || bool(key->modifiers() & Qt::ShiftModifier));
                event->accept(); return true;
            }
        }
        if (entry && entry->config["kind"]=="video" && event->type()==QEvent::MouseButtonDblClick &&
            (object==entry->surface || object==dynamic_cast<QObject*>(entry->view)) &&
            static_cast<QMouseEvent*>(event)->button()==Qt::LeftButton) {
            selectCard(id); toggleFullscreen(true); event->accept(); return true;
        }
        if (event->type()==QEvent::Enter) hoverCard(id,static_cast<QEnterEvent*>(event)->globalPosition().toPoint());
        else if (event->type()==QEvent::MouseMove) hoverCard(id,static_cast<QMouseEvent*>(event)->globalPosition().toPoint());
        else if (event->type()==QEvent::Wheel) hoverCard(id,static_cast<QWheelEvent*>(event)->globalPosition().toPoint(),true);
        else if (event->type()==QEvent::MouseButtonPress) {
            const auto* mouse=static_cast<QMouseEvent*>(event);
            hoverPosition=mouse->globalPosition().toPoint();
            if (mouse->button()==Qt::LeftButton && (nativeInput || object==entry->card)) markAnchor=id;
            selectCard(id);
            // Native activation alone can retain QWidget focus on a playback
            // control, especially when the pointer has not moved since Tab.
            if (nativeInput) entry->surface->setFocus(Qt::MouseFocusReason);
        }
    }
    if (!id.isEmpty() && event->type()==QEvent::ContextMenu && !object->property("previewContentContextMenu").toBool()) {
        auto* context=static_cast<QContextMenuEvent*>(event); selectCard(id);
        QMenu menu(this); populatePreviewMenu(&menu,id,true); menu.exec(context->globalPos());
        const auto entry=service->entries.value(id); if (entry && entry->card) static_cast<PreviewCard*>(entry->card)->activity();
        return true;
    }
    return QMainWindow::eventFilter(object,event);
}
void PreviewWindow::reportError(const QString& error) {
    feedback->showMessage(error,5000);
}
bool PreviewWindow::terminalFocus() const { return codexPanel && codexPanel->ownsFocus(); }
void PreviewWindow::openCodex() {
    if (!codexDock) {
        codexDock=new QDockWidget("Agent · originating conversation",this); codexDock->setObjectName("codexDock");
        if(auto* toggle=findChild<QToolButton*>("codexToggle"))
            connect(codexDock,&QDockWidget::visibilityChanged,toggle,&QToolButton::setChecked);
        codexDock->setAllowedAreas(Qt::RightDockWidgetArea); codexDock->setFeatures(QDockWidget::DockWidgetClosable);
        auto* content=new QWidget; auto* layout=new QVBoxLayout(content); layout->setContentsMargins(4,4,4,4);
        auto* actions=new QHBoxLayout; actions->setSpacing(3);
        auto button=[&](const QString& label,const QString& name,const QString& tip,const std::function<void()>& run) {
            auto* b=new QToolButton; b->setText(label); b->setObjectName(name); b->setToolTip(tip); b->setAutoRaise(true); b->setCursor(Qt::PointingHandCursor);
            b->setProperty("agentAction",true);
            b->setStyleSheet(Theme::actions()+"QToolButton { padding:4px 3px; }");
            if(name=="codexCollapse") {
                b->setAccessibleName("Collapse Agent");
                b->setIcon(Chrome::icon(Chrome::Symbol::Forward));
                b->setFixedWidth(28);
            }
            actions->addWidget(b); connect(b,&QToolButton::clicked,this,run);
        };
        button("View","dockReferenceView","Annotate and attach the current view",[this] { reference(); });
        button("Window","referenceWindow","Annotate the actual Preview interface",[this] { reference(true); });
        button("PNG…","attachPng","Attach another image to the draft",[this] {
            const auto path=QFileDialog::getOpenFileName(this,"Attach reference image",screenshotDirectory(),"Images (*.png *.jpg *.jpeg *.webp)");
            if (!path.isEmpty() && !codexPanel->pasteImage(path)) reportError("Wait for the agent composer before attaching an image.");
        });
        button("Follow asset","codexReconnect","Reconnect to the selected asset's originating conversation",[this] {
            const auto entry=service->entries.value(service->selected);
            codexPanel->attach(entry && !agentOrigin(entry->config).isEmpty()?agentOrigin(entry->config):service->fallbackAgentOrigin);
        });
        actions->addStretch();
        button("›","codexCollapse","Collapse right; keep conversation, draft and background work",[this] { collapseCodex(); });
        layout->addLayout(actions); codexPanel=new CodexPanel(service->agyChannels); layout->addWidget(codexPanel,1);
        codexDock->setWidget(content); codexDock->installEventFilter(this);
        addDockWidget(Qt::RightDockWidgetArea,codexDock);
        codexDock->show(); resizeCodex();
    }
    codexDock->show();
    // An open terminal stays pinned while hovering/navigating other assets.
    if (!codexPanel->describe(this)["connected"].toBool()) {
        const auto entry=service->entries.value(service->selected);
        codexPanel->attach(entry && !agentOrigin(entry->config).isEmpty()?agentOrigin(entry->config):service->fallbackAgentOrigin);
    }
}
void PreviewWindow::collapseCodex() { if (codexDock) codexDock->hide(); canvas->setFocus(); }
void PreviewWindow::resizeCodex() {
    if (!codexDock || !codexDock->isVisible()) return;
    resizingCodex=true;
    resizeDocks({codexDock},{qRound(width()*codexFraction)},Qt::Horizontal);
    resizingCodex=false;
}
QImage PreviewWindow::captureWindow() {
    if(comparisonPicker && comparisonPicker->isVisible())return comparisonPicker->grab().toImage();
    if (auto* editor=findChild<QDialog*>("referenceEditor"); editor && editor->isVisible()) return editor->grab().toImage();
    if (auto* modal=QApplication::activeModalWidget(); modal && isAncestorOf(modal)) return modal->grab().toImage();
    auto image=grab().toImage(); QPainter painter(&image);
    if (projectGrid->isVisible()) painter.setClipRect(QRect(projectGrid->viewport()->mapTo(this,QPoint()),projectGrid->viewport()->size()));
    for (const auto& entry:service->entries) if (entry->active && entry->view)
        painter.drawImage(QRect(entry->surface->mapTo(this,QPoint()),entry->surface->size()),entry->view->snapshot());
    for (const auto& entry:service->entries) if (entry->active && entry->card) static_cast<PreviewCard*>(entry->card)->compose(painter,this);
    painter.setClipping(false); composeNotice(painter); return image;
}
void PreviewWindow::reference(bool wholeWindow) {
    const auto entry=service->entries.value(service->selected);
    if (!entry || !entry->active || !entry->view) { reportError("Open a preview before capturing a reference."); return; }
    auto image=wholeWindow?captureWindow():entry->view->snapshot();
    if (image.isNull()) { reportError("This preview has no frame available yet."); return; }
    // Capture identity/state at the same moment as the frozen pixels.
    const auto metrics=entry->view->metrics();
    QString context="Preview reference: "+service->selected+"\nAsset: "+entry->config["path"].toString();
    if (metrics.contains("position")) context+="\nFrame time: "+QString::number(metrics["position"].toDouble(),'f',3)+" s";
    const auto state=entry->view->inspectionState();
    if (!state.isEmpty()) context+="\nView: "+QString::fromUtf8(QJsonDocument(state).toJson(QJsonDocument::Compact));
    editReference(std::move(image),wholeWindow?"window":service->selected,context,[this](const QString& path,const QString& detail) {
        openCodex(); return codexPanel->pasteImage(path,detail);
    },this);
}
void PreviewWindow::saveScreenshot(const QString& id,bool clipboard,bool wholeWindow) {
    const auto entry=service->entries.value(id);
    if (!wholeWindow && (!entry || !entry->view || !entry->active)) { reportError("Open a preview before taking a screenshot."); return; }
    QImage capture=wholeWindow?captureWindow():entry->view->snapshot();
    if (!wholeWindow) if (auto* image=dynamic_cast<ImageView*>(entry->view)) capture=image->pixels();
    if (capture.isNull()) { reportError("This preview is not ready for a screenshot."); return; }
    if (clipboard) { QGuiApplication::clipboard()->setImage(capture); feedback->showMessage("Image copied to clipboard",4000); return; }
    QString error; const auto path=saveReferencePng(capture,wholeWindow?"window":id,error);
    if (path.isEmpty()) reportError(error); else feedback->showMessage("Screenshot saved: "+path,7000);
}

void PreviewWindow::cameraViews(QMenu* menu,const QString& id) {
    const QList<std::pair<QString,QString>> views{{"Front","front"},{"Back","back"},{"Right","right"},{"Left","left"},{"Top","top"},{"Bottom","bottom"},{"Isometric","isometric"}};
    const QStringList keys{"1","Ctrl+1","3","Ctrl+3","7","Ctrl+7","9"};
    for (int i=0;i<views.size();++i) {
        auto* action=menu->addAction(views[i].first+"\t"+keys[i]);
        connect(action,&QAction::triggered,this,[this,id,view=views[i].second] {
            const auto result=service->request({{"method","camera_view"},{"id",id},{"view",view}});
            if (!result["ok"].toBool()) reportError(result["error"].toString());
        });
    }
}
void PreviewWindow::addOriginalFileActions(QMenu* menu,const QString& id) {
    auto* copy=menu->addAction(Chrome::desktop("edit-copy"),"Cop&y Original File");
#ifdef _WIN32
    auto* reveal=menu->addAction(Chrome::desktop("system-file-manager"),"Show in &Explorer");
#elif defined(Q_OS_MACOS)
    auto* reveal=menu->addAction(Chrome::desktop("system-file-manager"),"Show in &Finder");
#else
    auto* reveal=menu->addAction(Chrome::desktop("system-file-manager"),"Open in &Dolphin");
#endif
    const auto bindSource=[this,id,copy,reveal] {
        const auto entry=service->entries.value(id.isEmpty()?service->selected:id);
        const auto path=entry?entry->config["path"].toString():QString();
        const bool available=QFileInfo(path).isFile();
        for(auto* action:{copy,reveal}) {
            action->setData(path);
            action->setEnabled(available);
        }
    };
    bindSource();
    if(id.isEmpty()) connect(menu,&QMenu::aboutToShow,copy,bindSource);
    const auto sourceUrl=[this](QAction* action) {
        const auto path=action->data().toString();
        if(QFileInfo(path).isFile())return QUrl::fromLocalFile(path);
        reportError("Original file is unavailable: "+path);
        return QUrl();
    };
    connect(copy,&QAction::triggered,this,[this,copy,sourceUrl] {
        const auto url=sourceUrl(copy);
        if(url.isEmpty())return;
        auto* mime=new QMimeData;
        mime->setUrls({url});
        const auto encoded=url.toEncoded();
        // Dolphin can read its native URI list even when the desktop file-transfer portal is unavailable.
        mime->setData("application/x-kde4-urilist",encoded+"\r\n");
        mime->setData("application/x-kde-cutselection","0");
        mime->setData("x-special/gnome-copied-files","copy\n"+encoded);
        QGuiApplication::clipboard()->setMimeData(mime);
        feedback->showMessage("Copied original file: "+url.fileName(),4000);
    });
    connect(reveal,&QAction::triggered,this,[this,reveal,sourceUrl] {
        const auto url=sourceUrl(reveal);
        if(url.isEmpty())return;
#ifdef _WIN32
        const QString native=QDir::toNativeSeparators(url.toLocalFile());
        const bool started=QProcess::startDetached("explorer.exe",QStringList{"/select,"+native});
        if(!started)reportError("Could not start Explorer to show "+url.toLocalFile());
#elif defined(Q_OS_MACOS)
        if(!QProcess::startDetached("/usr/bin/open",{"-R",url.toLocalFile()}))
            reportError("Could not reveal the file in Finder");
#else
        const QStringList arguments{"--select",url.toString(QUrl::FullyEncoded)};
        const bool started=qEnvironmentVariableIsSet("ASSET_PREVIEW_FLATPAK")
            ? QProcess::startDetached("/usr/bin/flatpak-spawn",QStringList{"--host","dolphin"}+arguments)
            : QProcess::startDetached("dolphin",arguments);
        if(!started && !QDesktopServices::openUrl(QUrl::fromLocalFile(QFileInfo(url.toLocalFile()).absolutePath())))
            reportError("Could not open the folder for "+url.toLocalFile());
#endif
    });
}
void PreviewWindow::showOriginalFileMenu(const QString& id,const QPoint& position) {
    QMenu menu(this);
    addOriginalFileActions(&menu,id);
    menu.exec(position);
}
void PreviewWindow::populatePreviewMenu(QMenu* menu,const QString& id,bool context) {
    const auto entry=service->entries.value(id); if (!entry) return;
    const auto kind=entry->config["kind"].toString();
    auto action=[&](const QString& text,const QString& icon,const std::function<void()>& fn) {
        auto* result=menu->addAction(Chrome::desktop(icon),text); connect(result,&QAction::triggered,this,fn); return result;
    };
    addOriginalFileActions(menu,id);
    menu->addSeparator();
    action(isFullScreen()?"Exit &Full Screen\tEsc / F11":"&Full Screen\tF11","view-fullscreen",
        [this,kind] { toggleFullscreen(kind=="video"); });
    if (previewPresentation(kind).fit) action("&Fit View\tF","zoom-fit-best",[entry] { if (entry->view) entry->view->fit(); });
    if (auto* file=dynamic_cast<FileView*>(entry->view)) file->addNavigationActions(menu);
    if (kind=="model" || kind=="material") {
        action("&Reset Camera\tCtrl+Home","view-refresh",[entry] { if (entry->view) entry->view->resetView(); });
        cameraViews(menu->addMenu("Camera &Views"),id);
    }
    if (kind=="model") action(service->inspectionId==id?"Return to Preview":"Inspect 3D","edit-find",[this,id] {
        const auto result=service->request({{"method","inspect"},{"id",id},{"action",service->inspectionId==id?"close":"open"}});
        if (!result["ok"].toBool()) reportError(result["error"].toString());
    });
    menu->addSeparator();
    auto patch=[this,id](QJsonObject fields) {
        const auto result=service->request({{"method","settings"},{"id",id},{"settings",fields}});
        if (!result["ok"].toBool()) reportError(result["error"].toString());
    };
    const bool inspector=service->inspectionId==id && entry->config.value("inspection").toObject()["enabled"].toBool();
    populateSettings(menu,inspector?QString("inspection"):kind,entry->config["settings"].toObject(),patch,false,
        kind=="image" && entry->view && entry->view->metrics()["nearest"].toBool());
    const auto suffix=QFileInfo(entry->config["path"].toString()).suffix().toLower();
    if(kind=="model" && !inspector && (suffix=="vxz" || suffix=="ovoxel")) {
        auto* voxelMenu=menu->addMenu("O-Voxel View");
        const auto selected=entry->config["settings"].toObject()["ovoxel_mode"].toString("surface");
        auto* choices=new QActionGroup(voxelMenu);choices->setExclusive(true);
        const QList<std::pair<QString,QString>> modes{{"surface","Extracted raw surface"},{"cells","Raw voxel cells"},{"voxels","Occupied cell centers"},{"vertices","Decoded vertex positions"}};
        for(const auto& [mode,label]:modes) {
            auto* item=voxelMenu->addAction(label);item->setCheckable(true);item->setChecked(mode==selected);choices->addAction(item);
            item->setToolTip(mode=="cells"?"Exact occupied grid cells; checker shading identifies individual cells":
                mode=="voxels"?"Cell centers; marker diameter is 0.6 cell and scales with zoom":
                mode=="vertices"?"Decoded sub-cell positions; marker diameter is 0.36 cell and scales with zoom":
                "Surface extracted from the stored geometry; no filling or remeshing");
            connect(item,&QAction::triggered,this,[patch,mode]{patch({{"ovoxel_mode",mode}});});
        }
    }
    if (kind=="model" && entry->view) {
        const auto metrics=entry->view->metrics(),settings=entry->config["settings"].toObject();
        const auto clips=metrics["animations"].toArray();
        if (!clips.isEmpty()) {
            menu->addSection("Animation");
            action(metrics["paused"].toBool(true)?"Play Animation\tSpace":"Pause Animation\tSpace","media-playback-start",
                [patch,metrics] { patch({{"paused",!metrics["paused"].toBool(true)}}); });
            auto* clipMenu=menu->addMenu("Animation Clip");
            for (int i=0;i<clips.size();++i) {
                auto* item=clipMenu->addAction(clips[i].toString()); item->setCheckable(true); item->setChecked(metrics["animation"].toInt()==i);
                connect(item,&QAction::triggered,this,[patch,i] { patch({{"animation",i}}); });
            }
            auto* loop=menu->addAction("Loop Animation"); loop->setCheckable(true); loop->setChecked(settings["loop"].toBool(true));
            connect(loop,&QAction::triggered,this,[patch](bool value) { patch({{"loop",value}}); });
            auto* stepped=menu->addAction("Stepped Playback"); stepped->setCheckable(true);
            stepped->setChecked(settings["animation_stepped"].toBool());
            connect(stepped,&QAction::triggered,this,[patch](bool value) { patch({{"animation_stepped",value}}); });
            if (suffix=="glb" || suffix=="gltf") {
                auto* smooth=menu->addAction("Interpolate Holds"); smooth->setCheckable(true);
                smooth->setChecked(settings["animation_smooth_holds"].toBool());
                smooth->setToolTip("Interpolate glTF poses across authored STEP keys");
                connect(smooth,&QAction::triggered,this,[patch](bool value) { patch({{"animation_smooth_holds",value}}); });
            }
            action("Go to Animation Time…","media-seek-forward",[this,id] {
                const auto entry=service->entries.value(id);
                if (!entry || !entry->view) return;
                const auto playback=entry->view->metrics();
                bool accepted=false;
                const double position=QInputDialog::getDouble(this,"Go to Animation Time","Seconds",
                    playback["position"].toDouble(),0,playback["duration"].toDouble(),6,&accepted);
                if (accepted) {
                    const auto paused=service->request({{"method","settings"},{"id",id},{"settings",QJsonObject{{"paused",true}}}});
                    if (!paused["ok"].toBool()) { reportError(paused["error"].toString()); return; }
                    const auto seek=service->request({{"method","seek"},{"id",id},{"seconds",position}});
                    if (!seek["ok"].toBool()) reportError(seek["error"].toString());
                }
            });
            auto* frameRate=menu->addMenu("Animation Frame Rate");
            for (int value:{6,8,12,15,24,30,60,120}) {
                auto* item=frameRate->addAction(QString::number(value)+" fps"); item->setCheckable(true);
                item->setChecked(settings["animation_fps"].toInt(12)==value);
                connect(item,&QAction::triggered,this,[patch,value] { patch({{"animation_fps",value}}); });
            }
            for (int direction:{-1,1}) action(direction<0?"Previous Frame\t,":"Next Frame\t.","media-seek-forward",[this,id,direction] {
                const auto result=service->request({{"method","animation_step"},{"id",id},{"direction",direction}});
                if(!result["ok"].toBool())reportError(result["error"].toString());
            });
            auto* speed=menu->addMenu("Animation Speed");
            for (double value:{.001,.01,.05,.1,.25,.5,1.,2.,4.,8.,16.}) {
                auto* item=speed->addAction(QString::number(value)+"×"); item->setCheckable(true);
                item->setChecked(settings["animation_speed"].toDouble(1)==value);
                connect(item,&QAction::triggered,this,[patch,value] { patch({{"animation_speed",value}}); });
            }
        }
    }
    if (playbackKind(kind) || (kind=="model" && entry->view && !entry->view->metrics()["animations"].toArray().isEmpty())) {
        menu->addSeparator();
        action("Restart\tHome","media-skip-backward",[this,id] { service->request({{"method","seek"},{"id",id},{"seconds",0}}); });
        for (int delta:{-5,5}) action(delta<0?"Back 5 Seconds\tShift+Left":"Forward 5 Seconds\tShift+Right","media-seek-forward",[this,id,delta] {
            const auto entry=service->entries.value(id); if (entry && entry->view)
                service->request({{"method","seek"},{"id",id},{"seconds",std::max(0.0,entry->view->metrics()["position"].toDouble()+delta)}});
        });
    }
    if (context) {
        menu->addSeparator();
        action("Save &Screenshot\tCtrl+Shift+S","document-save",[this,id] { saveScreenshot(id); });
        action("Copy Image / Frame\tCtrl+Shift+C","edit-copy",[this,id] { saveScreenshot(id,true); });
        action("Annotate / Reference View…","edit-comment",[this] { reference(); });
        action("&Reload / Rebuild\tCtrl+R","view-refresh",[this,id] { service->request({{"method","reload"},{"id",id}}); });
        menu->addSeparator();
        action("&Close Preview\tCtrl+W","window-close",[this,id] { service->request({{"method","remove"},{"id",id}}); });
    }
}
void PreviewWindow::options(const QString& id) {
    const auto entry=service->entries.value(id); if (!entry) return;
    selectCard(id);
    QMenu menu(this); populatePreviewMenu(&menu,id,true);
    menu.exec(entry->optionsButton->mapToGlobal(QPoint(0,entry->optionsButton->height())));
    const auto current=service->entries.value(id); if (current && current->card) static_cast<PreviewCard*>(current->card)->activity();
}
void PreviewWindow::populateSettings(QMenu* menu,const QString& kind,const QJsonObject& settings,
    const std::function<void(QJsonObject)>& patch,bool defaults,bool automaticNearest) {
    if(kind=="graph") {menu->addSection("Recipe layout and saved-map previews");return;}
    if(kind=="file") {menu->addSection("File view, wrapping and context controls are above the document");return;}
    if(kind=="selection") {menu->addSection("Batch, single-option and decision filters are above the selection");return;}
    auto number=[&](const QString& label,const QString& key,double fallback,double maximum) {
        const auto value=settings[key].toDouble(fallback);
        auto* action=menu->addAction(QString("%1 · %2…").arg(label).arg(value));
        connect(action,&QAction::triggered,this,[this,patch,key,label,value,maximum] {
            bool accepted=false;
            const double next=QInputDialog::getDouble(this,"Preview settings",label,value,0,maximum,3,&accepted);
            if (accepted) patch({{key,next}});
        });
    };
    auto toggle=[&](const QString& label,const QString& key,bool defaultValue=false) {
        auto* action=menu->addAction(label); action->setCheckable(true); action->setChecked(settings[key].toBool(defaultValue));
        connect(action,&QAction::toggled,this,[patch,key](bool value) { patch({{key,value}}); }); return action;
    };
    auto choice=[&](const QString& label,const QString& key,const QStringList& labels,const QStringList& values,const QString& fallback) {
        auto* sub=menu->addMenu(label);
        for (int i=0;i<values.size();++i) {
            auto* action=sub->addAction(labels[i]); action->setCheckable(true); action->setChecked(settings[key].toString(fallback)==values[i]);
            connect(action,&QAction::triggered,this,[patch,key,value=values[i]] {
                QJsonObject changes{{key,value}};
                if(key=="edge_topology")changes["edges"]=true;
                patch(changes);
            });
            if(key=="edge_topology")action->setToolTip(values[i]=="source"?
                "Show original polygon boundaries. OBJ/PLY can retain quads; GLB/glTF surfaces contain triangles.":
                "Show triangle edges, including tessellation diagonals. Supported for OBJ, PLY and GLB/glTF.");
        }
    };
    if (kind=="image") {
        const bool nearest=settings["nearest"].toBool(automaticNearest);
        auto* aa=menu->addAction("&Anti-aliasing"); aa->setCheckable(true); aa->setChecked(!nearest);
        connect(aa,&QAction::toggled,this,[patch](bool enabled) { patch({{"nearest",!enabled}}); });
        auto* automatic=menu->addAction("A&utomatic anti-aliasing"); automatic->setCheckable(true);
        automatic->setChecked(!settings["nearest"].isBool());
        automatic->setToolTip("Disable AA for raster images up to 256 × 256 pixels; smooth larger images and vectors.");
        connect(automatic,&QAction::toggled,this,[patch,nearest](bool enabled) {
            patch({{"nearest",enabled?QJsonValue("auto"):QJsonValue(nearest)}});
        });
    }
    else if (playbackKind(kind)) {
        toggle("&Paused\tSpace","paused",kind=="audio"); toggle("&Muted\tM","muted",kind!="audio"); toggle("&Loop","loop",true);

    }
    else {
        menu->addSection("Display");
        if(!defaults && kind!="inspection")toggle("&4 View\tCtrl+Alt+Q","four_view");
        toggle("Show Face &Counts\tM","triangles",true);
        toggle("Show &Materials","materials",true);
        toggle("Show &Textures","textures",true)->setEnabled(settings["materials"].toBool(true));
        toggle("Lock &horizon","lock_horizon",true);
        if (kind!="inspection") { toggle("Ground Grid","grid",true); toggle("Axis Indicator","axes"); }
        toggle("Show Edges / Lines\tE","edges");
        if(!defaults && kind!="inspection")choice("Edge topology","edge_topology",{"Quads / source faces","Triangulated faces"},{"source","triangles"},"source");
        toggle("Orthographic Camera\t5 / Numpad 5","orthographic");
        choice("Floor / up axis","up_axis",{"Y up · XZ floor","Z up · XY floor"},{"y","z"},"y");
        if (kind!="inspection") {
            if(kind=="model" || defaults)
                choice("Model texture detail","texture_quality",{"Original","Fast GLB preview · 1024 px"},{"original","preview"},"original");
            choice("Lighting","lighting",{"Studio · HDRI + light kit","F3D light kit"},{"studio","lightkit"},"studio");
            number("Light intensity","light",1,5);
        } else menu->addSection("Authored lighting / inspection light kit");
        if (kind=="material") {
            choice("Sample shape","shape",{"Sphere","Cube","Plane"},{"sphere","cube","plane"},"sphere");
            number("Roughness (without ORM map)","roughness",0.5,1);
            number("Metallic (without ORM map)","metallic",0,1);
        }
    }
    menu->addSeparator();
    choice("Background","background",kind=="image"?QStringList{"Dark","Light","Checker"}:QStringList{"Dark","Light"},kind=="image"?QStringList{"dark","light","checker"}:QStringList{"dark","light"},kind=="image"?"checker":"dark");
}
void PreviewWindow::resizeEvent(QResizeEvent* e) {
    const bool dockVisible=codexDock && codexDock->isVisible();
    if (dockVisible) codexResizePending=true;
    QMainWindow::resizeEvent(e);
    if (!selection) return;
    refreshMarked();
    layoutChrome();
    const auto source=service->entries.value(service->selected);
    syncButton->setText(width()<760?"Sync":source && source->config["kind"]=="image"?"Sync pan / zoom":"Sync camera");

    if(explorer && explorer->isVisible() && width()<760 && explorer->width()>width()/3)
        explorerSplitter->setSizes({std::max(170,width()/3),std::max(250,width()*2/3)});
    if (gallerySplitter && gallerySplitter->isVisible() && width()<760 && overview->width()>width()/3)
        gallerySplitter->setSizes({std::max(140,width()/3),std::max(240,width()*2/3)});
    if (dockVisible) QTimer::singleShot(0,this,[this] { resizeCodex(); codexResizePending=false; });
}
void PreviewWindow::closeEvent(QCloseEvent* event) {
    leaveFullscreen();
    QSettings settings(service->statePath+"/window.ini",QSettings::IniFormat); settings.setValue("geometry",saveGeometry());
    settings.setValue("codex_fraction",codexFraction);
    for (const auto& entry:service->entries) if (entry->active) service->rememberThumbnail(*entry);
    hide(); service->reconcile(); event->ignore();
}
void PreviewWindow::hideEvent(QHideEvent* event) {
    if(comparisonPicker)comparisonPicker->reject();
    QMainWindow::hideEvent(event);
}
void PreviewWindow::changeEvent(QEvent* e) {
    QMainWindow::changeEvent(e);
    if(e->type()==QEvent::PaletteChange && explorer)styleChrome();
    if (e->type()==QEvent::WindowStateChange) {
        if (overview) overview->invalidate();
        if (isFullScreen()!=fullscreenMode) {
            if (isFullScreen()) {
                windowedState=static_cast<QWindowStateChangeEvent*>(e)->oldState() & ~(Qt::WindowFullScreen | Qt::WindowMinimized);
                windowedGeometry=normalGeometry();
            }
            fullscreenChanged();
        }
        QTimer::singleShot(0,service,&Service::reconcile);
    }
}
void PreviewWindow::dragEnterEvent(QDragEnterEvent* e) {
    acceptFileDrag(e);
}
void PreviewWindow::dropEvent(QDropEvent* e) {
    if (!acceptFileDrag(e)) return;
    const auto paths=droppedFiles(e->mimeData());
    // Switching selection may destroy the native drop receiver. Finish its Qt
    // event first, then open the copied paths through the window's lifetime.
    QTimer::singleShot(0,this,[this,paths] {
        const auto result=service->request({{"method","open"},{"paths",paths}});
        if (!result["ok"].toBool()) reportError(result["error"].toString());
    });
}
