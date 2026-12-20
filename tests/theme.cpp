#include "theme.h"
#include "chrome.h"
#include "preview_combo.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

static double luminance(const QColor& color) {
    const auto linear=[](double value) { return value<=.04045 ? value/12.92 : std::pow((value+.055)/1.055,2.4); };
    return .2126*linear(color.redF())+.7152*linear(color.greenF())+.0722*linear(color.blueF());
}
static double contrast(const QColor& first,const QColor& second) {
    auto a=luminance(first),b=luminance(second);
    return (std::max(a,b)+.05)/(std::min(a,b)+.05);
}
int main(int argc,char** argv) {
    QApplication app(argc,argv);
    const auto original=app.palette();
    QPixmap black(18,18); black.fill(Qt::black);
    const auto icon=Chrome::desktop("preview-test-missing-icon",QIcon(black));
    for (const auto& mode : {QString("dark"),QString("light")}) {
        Theme::apply(mode);
        const auto palette=app.palette();
        if (Theme::effective()!=mode || !app.testAttribute(Qt::AA_SetPalette)) return 1;
        if (QToolTip::palette()!=palette) return 4;
        for (const auto group : {QPalette::Active,QPalette::Inactive})
            for (const auto& roles : {std::pair{QPalette::WindowText,QPalette::Window},
                                     std::pair{QPalette::Text,QPalette::Base},
                                     std::pair{QPalette::ButtonText,QPalette::Midlight},
                                     std::pair{QPalette::PlaceholderText,QPalette::AlternateBase},
                                     std::pair{QPalette::PlaceholderText,QPalette::Midlight},
                                     std::pair{QPalette::Link,QPalette::AlternateBase},
                                     std::pair{QPalette::ButtonText,QPalette::Button},
                                     std::pair{QPalette::HighlightedText,QPalette::Highlight},
                                     std::pair{QPalette::ToolTipText,QPalette::ToolTipBase},
                                     std::pair{QPalette::PlaceholderText,QPalette::Base}})
                if (contrast(palette.color(group,roles.first),palette.color(group,roles.second))<4.5) return 2;
        const auto glyph=icon.pixmap(QSize(18,18),2.0).toImage();
        if(glyph.isNull() || glyph.pixelColor(glyph.rect().center())!=palette.buttonText().color()) return 13;
        if(mode=="dark") {
            const auto base=palette.color(QPalette::Base);
            if(base!=palette.color(QPalette::Window) || base.value()>32 || base.saturation()>105) return 5;
            if(palette.color(QPalette::AlternateBase).value()<=base.value()) return 6;
        }
        if(contrast(palette.highlight().color(),palette.button().color())<3.0) return 10;
        Chrome::Filter toggle("Group by project");
        toggle.resize(toggle.sizeHint());
        if(toggle.height()<30 || toggle.width()<toggle.fontMetrics().horizontalAdvance(toggle.text())+35) return 11;
        toggle.click();
        if(!toggle.isChecked()) return 12;
        QMenu menu;
        Popup::prepareMenu(&menu);
        auto* action=menu.addAction(icon,"Open Assets…");
        action->setShortcut(QKeySequence::Open);
        auto* divider=menu.addSeparator();
        menu.addAction("Close");
        menu.ensurePolished();
        menu.resize(menu.sizeHint());
        const auto row=menu.actionGeometry(action);
        const auto gap=menu.actionGeometry(divider);
        const int content=qMax(menu.fontMetrics().height(),menu.style()->pixelMetric(QStyle::PM_SmallIconSize));
        if(row.top()<=Popup::Inset || row.height()<content+6 || row.height()>content+12 ||
           gap.top()<=row.bottom() || gap.height()>9) return 14;
        PreviewComboBox picker;
        picker.setObjectName("layoutPicker");
        picker.setStyleSheet(Theme::controls(mode=="dark"));
        picker.addItems({"Single","2×2","3×3","4×4","Overview","Projects","Gallery"});
        picker.setCurrentIndex(4);
        const auto* list=qobject_cast<QListView*>(picker.view());
        if(!list || !list->uniformItemSizes() || picker.maxVisibleItems()>14) return 7;
        picker.show();
        picker.showPopup();
        app.processEvents();
        if(!list->isVisible() || list->width()<160 || list->sizeHintForRow(4)<32) return 8;
        picker.hidePopup();
        if(picker.currentIndex()!=4 || picker.currentText()!="Overview") return 9;
        picker.hide();
        Theme::apply("auto");
        if (app.testAttribute(Qt::AA_SetPalette) || app.palette().resolveMask()!=0 || app.palette()!=original ||
            QToolTip::palette().resolveMask()!=0 || QToolTip::palette()!=original) return 3;
    }
    std::puts("Dark/light text, selection, placeholder and tooltip contrast passed; Auto clears palette overrides and restores platform colors.");
}
