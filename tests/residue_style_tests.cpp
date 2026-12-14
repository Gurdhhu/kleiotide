#include "gui/residue_style.hpp"
#include <QCoreApplication>
#include <functional>
#include <iostream>
#include <stdexcept>
using namespace kleiotide;
namespace {void require(bool ok,const char* text){if(!ok)throw std::runtime_error(text);}}
int main(int argc,char** argv){QCoreApplication app(argc,argv);int passed=0,failed=0;auto run=[&](const char* name,const std::function<void()>& test){try{test();++passed;std::cout<<"PASS "<<name<<'\n';}catch(const std::exception& e){++failed;std::cerr<<"FAIL "<<name<<": "<<e.what()<<'\n';}};
run("Classic colors and case/U mapping retain existing display",[]{const auto p=ResiduePalette::Classic;require(residue_ink('A',p)==QColor(193,170,0)&&residue_ink('c',p)==QColor(0,0,255)&&residue_ink('G',p)==Qt::black&&residue_ink('T',p)==Qt::red,"Exact current colors");require(residue_ink('U',p)==residue_ink('t',p)&&residue_ink('~',p)==QColor(192,192,192)&&residue_ink('R',p)==QColor(110,70,130),"Case/gap/ambiguity legacy behavior");});
run("Kleio label preserves old sessions and Chromas uses exact requested colors",[]{require(palette_label(ResiduePalette::Classic)=="Kleio"&&palette_id(ResiduePalette::Classic)=="classic"&&palette_from_id("classic")==ResiduePalette::Classic,"Rename preserves legacy ID");const auto p=ResiduePalette::Chromas;const std::array<QColor,4> expected={QColor("#008040"),QColor("#0000FF"),QColor("#000000"),QColor("#FF0000")};require(palette_colors(p)==expected&&palette_from_id("chromas")==p,"Chromas base colors and metadata");for(char c:std::string("ACGTUacgtu")){const auto exact=expected[static_cast<std::size_t>(base_index(c))];require(residue_ink(c,p)==exact&&residue_paint(c,p,ResidueDisplay::Backgrounds).background==exact,"Chromas inks and backgrounds never darkened");}});
run("Alternative palette inks have at least 4.5 to one contrast on white",[]{for(const auto p:{ResiduePalette::AliView,ResiduePalette::SeaView,ResiduePalette::HighContrast,ResiduePalette::OkabeIto,ResiduePalette::TolBright})for(char c:std::string("ACGTUacgtuRYSWKMBDHVN?-~"))require(color_contrast(residue_ink(c,p),Qt::white)>=4.5,"Alternative ink contrast");require(std::abs(relative_luminance(Qt::white)-1.)<1e-8&&relative_luminance(Qt::black)==0.&&std::abs(color_contrast(Qt::black,Qt::white)-21.)<1e-8,"Luminance endpoints and contrast reference");});
run("Colored-cell glyphs retain readable contrast",[]{for(int i=0;i<residue_palette_count;++i)for(char c:std::string("ACGTUacgtuRYSWKMBDHVN?-~")){const auto paint=residue_paint(c,static_cast<ResiduePalette>(i),ResidueDisplay::Backgrounds);const auto contrast=color_contrast(paint.foreground,paint.background);
require(contrast>=4.5,"Readable colored cell");
if(i!=static_cast<int>(ResiduePalette::AliView)||base_index(c)>=0)
    require(contrast+1e-9>=color_contrast(paint.foreground==Qt::black?QColor(Qt::white):QColor(Qt::black),paint.background),"Best foreground contrast");}});
run("Monochrome/masks stay neutral and metadata IDs have safe defaults",[]{for(int i=0;i<residue_palette_count;++i)for(int j=0;j<3;++j){const auto p=static_cast<ResiduePalette>(i);const auto s=static_cast<ResidueDisplay>(j);require(palette_from_id(palette_id(p))==p&&display_from_id(display_id(s))==s,"Metadata roundtrip");const auto mask=residue_paint('A',p,s,true);require(mask.foreground==QColor(65,70,75)&&mask.background.alpha()==0,"Masks never get nucleotide styling");const auto mono=residue_paint('C',p,ResidueDisplay::Monochrome);require(mono.foreground==QColor(32,32,32)&&mono.background.alpha()==0,"Monochrome independent of palette");}require(palette_from_id("unknown")==ResiduePalette::Classic&&display_from_id("unknown")==ResidueDisplay::Letters,"Unknown/absent IDs use legacy defaults");});
run("New palettes use their reference swatches and retain hues on the selection band",[]{
    using P=ResiduePalette;
    require(palette_colors(P::AliView)==std::array<QColor,4>{QColor("#87d66c"),QColor("#6767f2"),QColor("#5a5a5a"),QColor("#e28f84")} &&
        palette_colors(P::SeaView)==std::array<QColor,4>{QColor("#e34e1b"),QColor("#83f54f"),QColor("#fefe54"),QColor("#181af5")},
        "Reference swatches match the project palettes");
    const QColor dark("#171e29"),selection("#e1ebfb");
    for (const auto p:{P::Classic,P::AliView,P::SeaView}) {
        for (const auto c:std::string_view("ACT")) {
            const auto ink=alignment_residue_paint(c,p,ResidueDisplay::Letters,default_residue_colors(),dark).foreground;
            const auto selected=selection_letter_ink(ink,dark);
            require(color_contrast(selected,selection)>=4.5&&selected.saturation()>0,"Dark-mode selection preserves its hue and contrast");
        }
    }
});
run("Custom colors apply to ambiguous symbols and selected backgrounds use opposite colors",[]{
    auto colors=default_residue_colors();
    colors[4]=Qt::yellow;colors[5]=Qt::green;
    const auto p=ResiduePalette::Custom;
    require(palette_from_id("custom")==p&&residue_ink('u',p,&colors)==Qt::yellow,"Custom RNA color is independent of T");
    const auto paint=residue_paint('r',p,ResidueDisplay::Backgrounds,false,&colors);
    require(paint.background==Qt::green&&opposite_color(paint.background)==Qt::red&&
            opposite_color(paint.foreground)==Qt::white,"Custom IUPAC color and opposing selection ink");
    require(opposite_color(Qt::white)==Qt::black&&opposite_color(Qt::black)==Qt::white&&
            opposite_color(Qt::blue)==Qt::yellow,"Requested selection color pairs");
});
std::cout<<passed<<" passed; "<<failed<<" failed\n";return failed?1:0;}
