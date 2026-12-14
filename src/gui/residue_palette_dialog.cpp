#include "gui/residue_palette_dialog.hpp"
#include "core/translation.hpp"
#include <QColorDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QPushButton>
#include <QVBoxLayout>

namespace kleiotide {
namespace {
template<class Colors>
QJsonObject encode_colors(const Colors& colors,std::string_view symbols){
    QJsonObject object;
    for(std::size_t i=0;i<colors.size();++i)
        object[QString(QChar::fromLatin1(symbols[i]))]=colors[i].name();
    return object;
}
template<class Colors>
Colors decode_colors(const QJsonObject& object,std::string_view symbols,Colors colors){
    for(std::size_t i=0;i<colors.size();++i){
        const QColor color(object[QString(QChar::fromLatin1(symbols[i]))].toString());
        if(color.isValid())colors[i]=color;
    }
    return colors;
}
void paint_swatch(QPushButton* button,const QColor& color){
    button->setStyleSheet(QString("QPushButton { background: %1; color: %2; }")
                              .arg(color.name(),black_or_white(color).name()));
}
template<class Colors, class Swatches>
void add_swatches(QWidget* parent,QGridLayout* grid,Colors& colors,Swatches& swatches,
                  std::string_view symbols,const QString& prefix,std::function<void()> changed={}){
    constexpr int perRow=5;
    for(std::size_t i=0;i<colors.size();++i){
        const QString symbol(QChar::fromLatin1(symbols[i]));
        auto* button=new QPushButton(symbol,parent);
        swatches[i]=button;
        button->setObjectName(prefix+symbol);
        button->setToolTip("Choose the color for "+symbol+".");
        button->setMinimumWidth(45);
        grid->addWidget(button,static_cast<int>(i/perRow),static_cast<int>(i%perRow));
        paint_swatch(button,colors[i]);
        QObject::connect(button,&QPushButton::clicked,parent,[parent,button,&colors,i,symbol,changed]{
            const auto color=QColorDialog::getColor(colors[i],parent,"Color for "+symbol);
            if(!color.isValid()||color==colors[i])return;
            colors[i]=color;
            paint_swatch(button,color);
            if(changed)changed();
        });
    }
}
}
QJsonObject encode_residue_colors(const CustomResidueColors& colors){
    return encode_colors(colors,custom_palette_symbols);
}
CustomResidueColors decode_residue_colors(const QJsonObject& object){
    return decode_colors(object,custom_palette_symbols,default_residue_colors());
}
AminoResidueColors default_amino_colors(){
    AminoResidueColors colors;
    for(std::size_t i=0;i<colors.size();++i)
        colors[i]=QColor::fromRgb(amino_acid_color(amino_palette_symbols[i]));
    return colors;
}
QJsonObject encode_amino_colors(const AminoResidueColors& colors){
    return encode_colors(colors,amino_palette_symbols);
}
AminoResidueColors decode_amino_colors(const QJsonObject& object){
    return decode_colors(object,amino_palette_symbols,default_amino_colors());
}

ResidueColorEditor::ResidueColorEditor(QWidget* parent):QWidget(parent){
    auto* grid=new QGridLayout(this);
    grid->setContentsMargins(0,0,0,0);
    add_swatches(this,grid,colors_,swatches_,custom_palette_symbols,"residueColor.",
                 [this]{if(colors_changed)colors_changed();});
}
void ResidueColorEditor::set_colors(const CustomResidueColors& colors){
    colors_=colors;
    for(std::size_t i=0;i<colors_.size();++i)paint_swatch(swatches_[i],colors_[i]);
}
AminoColorEditor::AminoColorEditor(QWidget* parent,std::function<void(const AminoResidueColors&)> apply):QWidget(parent){
    auto* layout=new QVBoxLayout(this);
    layout->setContentsMargins(0,0,0,0);
    auto* grid=new QGridLayout;
    layout->addLayout(grid);
    add_swatches(this,grid,colors_,swatches_,amino_palette_symbols,"aminoColor.");
    auto* reset=new QPushButton("Restore default amino acid palette",this);
    reset->setObjectName("settingsRestoreAminoColors");
    auto* buttonRow=new QHBoxLayout;
    buttonRow->addWidget(reset);
    auto* applyButton=new QPushButton("Apply palette to current session",this);
    applyButton->setObjectName("settingsApplyAminoColors");
    applyButton->setToolTip("Apply these amino acid colors to the open alignment and its translation.");
    applyButton->setEnabled(bool(apply));
    buttonRow->addWidget(applyButton);
    buttonRow->addStretch();
    layout->addLayout(buttonRow);
    connect(applyButton,&QPushButton::clicked,this,[this,apply=std::move(apply)]{
        if (apply) apply(colors_);
    });
    connect(reset,&QPushButton::clicked,this,[this]{set_colors(default_amino_colors());});
}
void AminoColorEditor::set_colors(const AminoResidueColors& colors){
    colors_=colors;
    for(std::size_t i=0;i<colors_.size();++i)paint_swatch(swatches_[i],colors_[i]);
}

std::optional<CustomResidueColors> choose_residue_colors(QWidget* parent,CustomResidueColors colors){
    QDialog dialog(parent);
    dialog.setWindowTitle("Custom residue palette");
    dialog.setObjectName("customResiduePalette");
    QVBoxLayout layout(&dialog);
    ResidueColorEditor editor(&dialog);
    editor.set_colors(colors);
    layout.addWidget(&editor);
    QDialogButtonBox buttons(QDialogButtonBox::RestoreDefaults|QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);
    layout.addWidget(&buttons);
    QObject::connect(buttons.button(QDialogButtonBox::RestoreDefaults),&QPushButton::clicked,&dialog,[&]{
        editor.set_colors(default_residue_colors());
    });
    QObject::connect(&buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    QObject::connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if(dialog.exec()==QDialog::Accepted)return editor.colors();
    return {};
}
}
