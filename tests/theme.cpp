#include "theme.h"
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
    for (const auto& mode : {QString("dark"),QString("light")}) {
        Theme::apply(mode);
        const auto palette=app.palette();
        if (Theme::effective()!=mode || !app.testAttribute(Qt::AA_SetPalette)) return 1;
        if (QToolTip::palette()!=palette) return 4;
        for (const auto group : {QPalette::Active,QPalette::Inactive})
            for (const auto& roles : {std::pair{QPalette::WindowText,QPalette::Window},
                                     std::pair{QPalette::Text,QPalette::Base},
                                     std::pair{QPalette::ButtonText,QPalette::Button},
                                     std::pair{QPalette::HighlightedText,QPalette::Highlight},
                                     std::pair{QPalette::ToolTipText,QPalette::ToolTipBase},
                                     std::pair{QPalette::PlaceholderText,QPalette::Base}})
                if (contrast(palette.color(group,roles.first),palette.color(group,roles.second))<4.5) return 2;
        if(mode=="dark") {
            const auto base=palette.color(QPalette::Base);
            if(base!=palette.color(QPalette::Window) || base.value()>12 || base.saturation()>35) return 5;
            if(palette.color(QPalette::AlternateBase).value()<=base.value()) return 6;
        }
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
        if(!list->isVisible() || list->width()<160 || list->sizeHintForRow(4)<25) return 8;
        picker.hidePopup();
        if(picker.currentIndex()!=4 || picker.currentText()!="Overview") return 9;
        picker.hide();
        Theme::apply("auto");
        if (app.testAttribute(Qt::AA_SetPalette) || app.palette().resolveMask()!=0 || app.palette()!=original ||
            QToolTip::palette().resolveMask()!=0 || QToolTip::palette()!=original) return 3;
    }
    std::puts("Dark/light text, selection, placeholder and tooltip contrast passed; Auto clears palette overrides and restores platform colors.");
}
