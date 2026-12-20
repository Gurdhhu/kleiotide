#pragma once
#include "gui/blast_data.hpp"
#include <QPainter>
#include <QStyledItemDelegate>
#include <QToolButton>

Q_DECLARE_METATYPE(kleiotide::BlastGraphic)

namespace kleiotide {
inline QToolButton* advanced_blast(QWidget* group) {
    auto* button=new QToolButton;
    button->setText("Advanced");
    button->setObjectName("blastAdvanced");
    button->setToolTip("Show scoring and masking options.");
    button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    button->setArrowType(Qt::RightArrow);
    button->setCheckable(true);
    group->hide();
    QObject::connect(button,&QToolButton::toggled,group,[button,group](bool on){
        group->setVisible(on);
        button->setArrowType(on?Qt::DownArrow:Qt::RightArrow);
    });
    return button;
}

class BlastGraphicDelegate final:public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    static constexpr int role=Qt::UserRole+1;
    static QString description(const BlastGraphic& graphic) {
        QStringList lines{QString("Full query · %1 positions").arg(graphic.length),
            "Identity: orange <70%, purple ≥70%, blue ≥90%, teal ≥98%"};
        for(const auto& span:graphic.spans)
            lines.append(QString("%1–%2 · %3%").arg(span.first).arg(span.last).arg(span.identity,0,'f',1));
        return lines.join('\n');
    }
    QString displayText(const QVariant&,const QLocale&) const override { return {}; }
    void paint(QPainter* painter,const QStyleOptionViewItem& option,const QModelIndex& index) const override {
        QStyledItemDelegate::paint(painter,option,index);
        const auto graphic=index.data(role).value<BlastGraphic>();
        if(!graphic.length)return;
        painter->save();
        painter->setClipRect(option.rect);
        const auto area=option.rect.adjusted(6,4,-6,-4);
        const double scale=double(area.width())/graphic.length;
        const int tracks=std::max(1,std::min(int(graphic.spans.size()),area.height()/5));
        const int height=std::clamp(area.height()/tracks-1,3,8);
        painter->setPen(QColor("#9da8b5"));
        for(int track=0;track<tracks;++track){
            const int y=area.center().y()+(2*track+1-tracks)*(height+1)/2;
            painter->drawLine(area.left(),y,area.right(),y);
        }
        int row=0;
        for(const auto& span:graphic.spans){
            const int y=area.center().y()+(2*row+1-tracks)*(height+1)/2;
            const auto ink=span.identity>=98?"#009779":span.identity>=90?"#3586ed":
                           span.identity>=70?"#a067c9":"#ed8c2c";
            painter->fillRect(QRectF(area.left()+(span.first-1)*scale,y-height/2,
                              std::max(1.,(span.last-span.first+1)*scale),height),QColor(ink));
            row=(row+1)%tracks;
        }
        painter->restore();
    }
};
}
