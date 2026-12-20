#pragma once
#include "viewer.h"
#include "library_source.h"
#include "agy_conversation.h"
#include "dependency_metadata.h"
#include "preview_cache.h"
#include "preview_preload.h"
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QLocalServer>
#include <QMainWindow>
#include <QMap>
#include <QProcess>
#include <QPoint>
#include <QPointer>
#include <QSet>
#include <QTimer>
#include <memory>
#include <optional>
#include <utility>

namespace Library { class Rail; }
class QSlider;
class QMenu;
class QAction;
class QShortcut;
class QLabel;
class QComboBox;
class QGridLayout;
class QFrame;
class QCheckBox;
class QToolButton;
class QDockWidget;
class InspectionPanel;
class FullscreenNotice;
class PreviewStatus;
class CodexPanel;
class Service;
class OverviewGrid;
class ProjectGrid;
class QSplitter;
class QVBoxLayout;
class QDialog;
class QLineEdit;
class QTreeWidget;
class QTreeWidgetItem;

struct PublicationSnapshot {
    QMap<QString,QString> stamps;
    bool complete=false;
    bool operator==(const PublicationSnapshot&) const = default;
};

struct Entry {
    QJsonObject config;
    QString status = "Suspended", log;
    QMap<QString, QString> stamps;
    mutable preview::DependencyMetadata dependencyMetadata;
    PublicationSnapshot pendingOutputs, publishedOutputs;
    mutable QMap<QString,std::pair<QString,bool>> imageCoverage;
    bool publicationValid = false, forceGeneratorReload = false;
    PreviewView* view = nullptr;
    QWidget* surface = nullptr;
    QFrame* card = nullptr;
    QLabel* statusLabel = nullptr;
    QToolButton* optionsButton = nullptr;
    std::unique_ptr<QProcess> process;
    std::unique_ptr<QTimer> deadline;
    bool active = false, rerun = false;
    int builds = 0, revisions = 0, retries = 0;
    quint64 token = 0;
    QJsonObject inspectionView, reviewDocument;
    QJsonValue previewResumeTime;
    QString inspectionTool = "parts";
    QString reviewDigest, reviewStamp, markerRevision, markerDigest;
    qint64 reviewRevision = 0;
    bool reviewEstablished = false;
    bool inspectionNotificationPending = false;
    QString thumbnailSource;
    QStringList thumbnailDependencies;
    QMap<QString,QString> thumbnailManifests;
    bool thumbnailUnavailable=false;
};

class PreviewWindow final : public QMainWindow {
public:
    explicit PreviewWindow(Service* service);
    ~PreviewWindow() override;
    void present(bool activate=true);
    void navigation(bool step=false);
    void arrange(const QStringList& ids,bool step=false);
    void createCard(Entry& entry,QFrame* retained=nullptr);
    void removeCard(Entry& entry);
    void reportError(const QString& error);
    void refreshInspection();
    void refreshPartPreviews(const QString&,const QJsonObject&);
    bool commitInspectionControls();
    QJsonObject inspectionDraft() const;
    void restoreInspectionDraft(const QJsonObject&);
    void restoreWindowState(const QJsonObject&);
    bool isolatesPreview() const { return isFullScreen() && fullscreenFocus; }
    QJsonObject presentation() const;
    QJsonObject referenceControls() const;
    void composeNotice(QPainter&);
    void openCodex();
    void collapseCodex();
    bool terminalFocus() const;
    void reference(bool wholeWindow=false);
    QImage captureWindow();
    bool overviewVisible() const;
    QStringList overviewIds() const;
    void refreshOverview(bool reset=false);
    void prepareThumbnails();
    void scheduleThumbnailPreparation();
    QStringList thumbnailWatchIds() const;
    QStringList prepareProjects();
protected:
    void closeEvent(QCloseEvent*) override;
    void changeEvent(QEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void hideEvent(QHideEvent*) override;
    void keyPressEvent(QKeyEvent*) override;
    bool eventFilter(QObject*, QEvent*) override;
private:
    friend class Service;
    std::shared_ptr<Entry> thumbnailEntry(const QString&) const;
    void options(const QString& id);
    void switchInspectionMode(int index);
    void populatePreviewMenu(QMenu*, const QString& id, bool context);
    void addOriginalFileActions(QMenu*, const QString& id={});
    void showOriginalFileMenu(const QString& id, const QPoint& position);
    void cameraViews(QMenu*,const QString& id);
    void saveScreenshot(const QString& id, bool clipboard=false, bool wholeWindow=false);
    void selectCard(const QString& id);
    void markCard(const QString& id, Qt::KeyboardModifiers modifiers);
    void refreshMarked();
    void closeMarked();
    void hoverCard(const QString& id, const QPoint& position, bool explicitInput=false);
    void setupMenus(QToolButton* openButton);
    void setupIncomingButton();
    QJsonObject incomingPresentation() const;
    void refreshIncomingButton();
    void openAllIncoming();
    void dismissAllIncoming();
    QToolButton* incomingButton=nullptr;
    void compareWith();
    void refreshComparisonPicker();
    void updateOverviewCount();
    void toggleFullscreen(bool focusPreview=false);
    void leaveFullscreen();
    void fullscreenChanged();
    void resizeCodex();
    void refreshViewActions();
    void refreshExplorer();
    void organizeProject(const QString& id,const QPoint& position);
    void setExplorerVisible(bool visible);
    QJsonObject explorerPresentation() const;
    void populateSettings(QMenu*,const QString&,const QJsonObject&,const std::function<void(QJsonObject)>&,bool defaults=false,bool automaticNearest=false);
    QAction *closeAction, *closeSelectedAction, *reopenAction, *saveAction, *copyAction;
    QAction* fitAction;
    QList<QAction*> modelActions;
    QList<QShortcut*> modelShortcuts;
    QShortcut* toggleImageShortcut = nullptr;
    QCheckBox* syncButton;
    Service* service;
    QWidget* canvas;
    QWidget* previewBody=nullptr;
    QGridLayout* grid;
    QLabel* position;
    QComboBox* selection=nullptr;
    QToolButton* explorerToggle=nullptr;
    QTreeWidget* explorer=nullptr;
    QSplitter* explorerSplitter=nullptr;
    struct ExplorerRow {
        QString id,label,parent;
        bool operator==(const ExplorerRow&) const = default;
    };
    QList<ExplorerRow> explorerGroups;
    QList<preview::LibrarySource> explorerFiles;
    QHash<QString,QTreeWidgetItem*> explorerItems;
    QList<preview::LibrarySource> pickerFiles;
    QStringList pickerIds;
    QString explorerSelection;
    int explorerWidth=270;
    QComboBox* inspectionMode=nullptr;
    QToolButton* previous;
    QToolButton* next;
    QComboBox* density;
    QToolButton* closeAllButton;
    OverviewGrid* overview=nullptr;
    QLineEdit* overviewSearch=nullptr;
    QShortcut* findOverview=nullptr;
    struct OverviewSearchReturn {
        QString resultId;
        QString projectFilter;
        bool grouped;
        bool unviewedOnly;
        bool incomingOnly;
        bool focusSearch;
        int scroll;
    };
    std::optional<OverviewSearchReturn> overviewSearchReturn;
    struct InlineModel { std::shared_ptr<Entry> entry; QString key; };
    QHash<QString,InlineModel> inlineModels;
    QPointer<QDialog> comparisonPicker;
    OverviewGrid* comparisonGrid=nullptr;
    QLineEdit* comparisonSearch=nullptr;
    QString comparisonSource;
    ProjectGrid* projectGrid=nullptr;
    QSplitter* gallerySplitter=nullptr;
    QWidget* galleryBody=nullptr;
    QWidget* galleryShelf=nullptr;
    QVBoxLayout* galleryLayout=nullptr;
    void styleChrome();
    Library::Rail* library=nullptr;
    QWidget *workspace=nullptr, *modeSwitch=nullptr, *sizeControls=nullptr;
    QLabel *libraryTitle=nullptr, *libraryCount=nullptr;
    QSlider *thumbnailSize=nullptr;
    QToolButton *brand=nullptr, *menuButton=nullptr;
    QList<QToolButton*> layouts;
    bool menuPinned=false;
    void layoutChrome();
    void refreshLibrary();
    void setupApplicationMenu();
    void quickSwitch();
    QPointer<QDialog> switcher;
    QWidget* projectTools=nullptr;
    QComboBox* projectFilter=nullptr;
    QComboBox* projectDensity=nullptr;
    QCheckBox* groupProjects=nullptr;
    QCheckBox* unviewedOnly=nullptr;
    QCheckBox* incomingOnly=nullptr;
    QToolButton* dismissIncoming=nullptr;
    QSet<QString> marked;
    QString markAnchor;
    QPoint hoverPosition;
    QString hoverTarget;
    QDockWidget* codexDock = nullptr;
    CodexPanel* codexPanel = nullptr;
    double codexFraction = 7.0/16.0;
    bool resizingCodex = false, codexResizePending = false;
    QDockWidget* inspectionDock = nullptr;
    InspectionPanel* inspectionPanel = nullptr;
    QAction* inspectAction = nullptr;
    QAction* fullscreenAction = nullptr;
    PreviewStatus* feedback=nullptr;
    FullscreenNotice* fullscreenNotice = nullptr;
    bool fullscreenFocus = false, fullscreenMode = false;
    bool thumbnailWatchScheduled=false,thumbnailPrepareScheduled=false;
    QTimer thumbnailInputQuiet;
    Qt::WindowStates windowedState;
    QRect windowedGeometry;
};

class Service final : public QObject {
    Q_OBJECT
public:
    Service(QString socketPath, QString statePath, QString runtimePath={});
    ~Service() override;
    bool start(QString& error);
    QJsonObject request(const QJsonObject&, bool agent=false);
    void openDesktopFiles(const QStringList&);
    void reconcile();
    QJsonObject navigate(int delta);
    void save();
    void inspectionChanged(const QString& id,const QJsonObject& state,bool persist);
    void syncCamera(const QString& id);
    QJsonObject inspectionRequest(const QJsonObject&, bool deferOpen=false);
    QJsonObject restartRequest(const QJsonObject&);
    QJsonObject annotationRequest(const QJsonObject&);
    QJsonObject inspectionState(const QString& id);
    void inspectionEvent(const QString& id);
    int pageSize() const { return window && window->isolatesPreview()?1:layout=="grid"?gridSize*gridSize:1; }
    QStringList order;
    QStringList comparison;
    bool cameraSync=true;
    bool syncingCamera=false;
    int projectDirection=1;
    QMap<QString, std::shared_ptr<Entry>> entries;
    QString selected, layout = "overview", socketPath, statePath, runtimePath;
    QString thumbnailDirectory;
    QString inspectionId;
    QJsonObject restartDraft;
    QJsonObject fallbackAgentOrigin;
    AgyChannels agyChannels;
    int gridSize = 2;
    QJsonObject projects;
    QStringList projectOrder;
    QString projectFilterId;
    QString ungroupedCurrent, newestUngrouped;
    bool groupByProject = true;
    bool overviewUnviewedOnly = false;
    bool overviewIncomingOnly = false;
    int projectGridSize = 0;
    QJsonArray projectRows() const;
    QString projectCurrent(const QString& id) const;
    QStringList overviewOrder() const;
    QStringList incomingEntryIds() const;
    QStringList orderedProjects() const;
    bool matchesProject(const QString& project,const QString& filter) const;
    QString validateProjectParent(const QString& id,const QJsonValue& parent) const;
    preview::PreviewCache cache;
    std::unique_ptr<PreviewWindow> window;
private:
    friend class PreviewWindow;
    void publishSources(QList<preview::LibrarySource>);
    QList<preview::LibrarySource> sources;
    QHash<QString,QStringList> membersByProject;
    QList<QJsonObject> savedEntries;
    QByteArray encodedEntries;
    QList<int> encodedEnds;
    bool protectView=true;
    bool backgroundPublication=false;
    bool reconciling=false;
    QJsonArray incoming;
    void loadIncoming();
    bool writeIncoming(const QJsonArray&, bool refresh=true);
    QJsonObject notifyIncoming(QJsonObject target);
    QJsonObject notifyFiles(const QJsonArray& ids);
    void pruneIncoming();
    QString noticeLabel(const QJsonObject&) const;
    bool protectsEntry(const QString& id) const;
    bool activationScheduled=false;
    quint64 thumbnailEpoch=0;
    bool eventFilter(QObject*, QEvent*) override;
    QJsonObject add(QJsonObject config, bool restore = false, bool makeCurrent = true, const QString& projectLabel = {},
                    bool projectMetadataChanged=false,bool recoverPair=false);
    QJsonObject select(const QString& id,bool updateViews=true,bool single=false,bool makeCurrent=false);
    QString closeTarget(const QString& id) const;
    void preloadReturnTarget(bool settled=false);
    QString thumbnailKey(Entry&);
    void rememberThumbnail(Entry&);
    QString validate(QJsonObject& config, bool restore = false);
    QStringList dependencies(const Entry&) const;
    PublicationSnapshot outputStamps(const Entry&) const;
    bool currentPublication(const Entry&) const;
    void recordPublication(Entry&);
    void markViewedIfReady(Entry&);
    void watchers();
    void changed();
    void reload(const QString& id);
    void reconcileViews(const QString& stepFrom);
    void activate(const QString& id,QFrame* retained=nullptr);
    void deactivate(const QString& id,bool retainCard=false);
    void build(const QString& id);
    void stopBuilder(Entry&);
    void status(Entry&, const QString&);
    QJsonObject describe(const Entry&) const;
    void replaceInspectionView(const QString& id);
    void cacheReview(Entry&);
    void updateInspectionMarkers(const QString& id);
    QString theme = "auto";
    QString closeBehavior = "left";
    PreviewPreloader preloader{&cache};
    QTimer projectPreloadDelay;
    QString pendingProjectPreload;
    QJsonObject preferences;
    QStringList selectionHistory;
    struct ClosedEntry { QJsonObject config; qsizetype index; };
    struct ClosedNotice { QJsonObject target; qsizetype fromBack; };
    struct CloseAction {
        QList<ClosedEntry> entries;
        QList<ClosedNotice> incoming;
        QString selected;
        QJsonObject projects;
        QStringList projectOrder;
    };
    QList<CloseAction> closeHistory;
    CloseAction prepareClose(const QStringList& oldOrder, const QString& oldSelected,
                             const QJsonObject& oldProjects, const QStringList& oldProjectOrder) const;
    void rememberClose(CloseAction action);
    bool dismissIncoming(QJsonArray targets);
    QJsonArray mergeClosedIncoming(const QList<ClosedNotice>& notices, QJsonArray* added=nullptr) const;
    qsizetype closedPreviewCount() const;
    QJsonObject reopenClosed();
    QLocalServer server;
    QLocalSocket* activeSocket = nullptr;
    QFileSystemWatcher watcher;
    QSet<QString> registeredPaths, extraWatches;
    QStringList subscribedFiles, subscribedDirectories;
    bool completeWatches=false;
    QTimer debounce;
    int clients = 0;
    bool releasedViews = false;
};
