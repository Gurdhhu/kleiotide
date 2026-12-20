#include "gui/panel_close.hpp"
#include <QSettings>
#include <QCheckBox>
#include <QCryptographicHash>
#include "gui/chromatogram_view.hpp"
#include "core/double_peaks.hpp"
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QPainterPath>
#include <QComboBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>
#include <QWheelEvent>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <cctype>
#include <limits>
namespace kleiotide {
namespace {
QString position_text(const TracePosition& position,std::size_t column) {
    auto text=QString("Column %1 · %2").arg(static_cast<qulonglong>(column+1)).arg(QChar(position.current));
    if(position.originalCall){
        text+=QString(" · imported call %1 (%2)").arg(static_cast<qulonglong>(*position.originalCall+1)).arg(QChar(position.imported));
        if(position.edited)text+=" · substituted; original signal retained; no quality assigned to substitution";
        else if(position.quality)text+=QString(" · imported Q=%1").arg(*position.quality);
        else text+=" · quality unavailable";
    }else if(is_gap(position.current))text+=" · gap; no original peak or quality";
    else text+=position.inferred?" · inserted symbol; inferred signal position; no original call or measured quality":" · inserted symbol; no original call or measured quality";
    if(position.adjusted)text+=" · manually positioned";
    return text;
}
}
TraceCanvas::TraceCanvas(QWidget* parent):QAbstractScrollArea(parent) {
    setObjectName("traceCanvas");setMinimumHeight(100);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOn);setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    viewport()->setMouseTracking(true);setFocusPolicy(Qt::ClickFocus);
    viewport()->setAttribute(Qt::WA_OpaquePaintEvent);
    connect(horizontalScrollBar(),&QScrollBar::valueChanged,this,[this]{invalidate_render_cache();});
    update_scrollbar();
}
double TraceCanvas::raw_from_oriented(double sample)const {return row_.trace->reversed?static_cast<double>(row_.trace->original->channels[0].size()-1)-sample:sample;}
double TraceCanvas::displayed(double sample)const {return aligned_?coordinates_->column_for_sample(sample):raw_from_oriented(sample);}
double TraceCanvas::original(double coordinate)const {return aligned_?coordinates_->sample_for_column(coordinate):raw_from_oriented(coordinate);}
int TraceCanvas::plot_left()const {return std::max(80,labelGutter_+6);}
double TraceCanvas::coordinate_at(double x)const {return (horizontalScrollBar()->value()+x-plot_left())/pixels_per_unit()+origin();}
double TraceCanvas::sample_x(double sample)const {return (displayed(sample)-origin())*pixels_per_unit()+plot_left()-horizontalScrollBar()->value();}
double TraceCanvas::sample_at(double x)const {return original(coordinate_at(x));}
double TraceCanvas::column_x(std::size_t column)const {return aligned_?(static_cast<double>(column)+.5-origin())*pixels_per_unit()+plot_left()-horizontalScrollBar()->value():sample_x(position(column).sample);}
void TraceCanvas::set_alignment_spacing(bool enabled){if(aligned_==enabled)return;aligned_=enabled;update_scrollbar();center_column(column_);invalidate_render_cache();}
void TraceCanvas::set_alignment_columns(std::size_t columns){if(alignmentColumns_==columns)return;alignmentColumns_=columns;update_scrollbar();}
void TraceCanvas::set_selection(std::size_t start,std::size_t width,bool blue){if(selectionStart_==start&&selectionWidth_==width&&blue_==blue)return;selectionStart_=start;selectionWidth_=width;blue_=blue;viewport()->update(QRect(0,0,viewport()->width(),18));}
void TraceCanvas::set_sequence(const Sequence* row) {
    if(!row||!row->trace){if(!active_)return;active_=false;row_=Sequence{};coordinates_.reset();currentColumns_.clear();currentSamples_.clear();originalColumns_.clear();draggedOrdinal_.reset();draggedSample_.reset();insertionSample_.reset();pickedCall_.reset();interacting_=false;update_scrollbar();invalidate_render_cache();return;}
    if(active_&&row_.id==row->id&&row_.trace==row->trace&&row_.symbols.text()==row->symbols.text())return;
    const bool newSignal=!active_||row_.trace->original!=row->trace->original;
    const bool newRow=!active_||row_.id!=row->id;
    row_=*row;active_=true;coordinates_.emplace(row_);currentColumns_.clear();
    rebuild_positions();
    pickedCall_.reset();insertionSample_.reset();draggedOrdinal_.reset();draggedSample_.reset();
    column_=newRow?0:std::min(column_,row_.symbols.size());
    if(newSignal){maximum_=1.;for(const auto& channel:row_.trace->original->channels)for(auto value:channel)maximum_=std::max(maximum_,static_cast<double>(value));}
    update_scrollbar();if(newRow)center_column(column_);invalidate_render_cache();
}
void TraceCanvas::rebuild_positions(){
    currentColumns_.clear();
    const auto& link=*row_.trace;const auto& evidence=*link.original;
    originalColumns_.assign(evidence.calls.size(),{});
    for(std::size_t c=0;c<row_.symbols.size();++c)if(!is_gap(row_.symbols.text()[c])){
        const auto ordinal=currentColumns_.size();currentColumns_.push_back(c);const auto call=link.originalCalls[ordinal];
        if(call>=0)originalColumns_[static_cast<std::size_t>(call)]=c;
    }
    currentSamples_=trace_sample_positions(link);

}
TracePosition TraceCanvas::position(std::size_t column)const {
    TracePosition result;if(!active_)return result;column=std::min(column,row_.symbols.size());
    const auto& link=*row_.trace;const auto& evidence=*link.original;
    const auto ordinal=static_cast<std::size_t>(std::lower_bound(currentColumns_.begin(),currentColumns_.end(),column)-currentColumns_.begin());
    result.current=column<row_.symbols.size()?row_.symbols.text()[column]:'~';
    if(!is_gap(result.current)){
        result.sample=currentSamples_[ordinal];
        result.adjusted=!link.adjustedPeaks.empty()&&link.adjustedPeaks[ordinal]>=0;
        result.inferred=!result.adjusted&&!link.inferredPeaks.empty()&&link.inferredPeaks[ordinal]>=0;const auto call=link.originalCalls[ordinal];
        if(call>=0){const auto index=static_cast<std::size_t>(call);result.originalCall=index;result.imported=link.reversed?trace_complement(evidence.calls[index]):evidence.calls[index];
            result.edited=std::toupper(static_cast<unsigned char>(result.current))!=std::toupper(static_cast<unsigned char>(result.imported));
            if(!result.edited&&!evidence.quality.empty())result.quality=evidence.quality[index];}
        return result;
    }
    if(currentSamples_.empty())result.sample=0;
    else if(!ordinal)result.sample=currentSamples_.front();
    else if(ordinal>=currentSamples_.size())result.sample=currentSamples_.back();
    else result.sample=(currentSamples_[ordinal-1]+currentSamples_[ordinal])*.5;
    return result;
}
void TraceCanvas::update_scrollbar() {
    auto labelFont=font();labelFont.setPointSize(9);
    labelGutter_=QFontMetrics(labelFont,viewport()).horizontalAdvance("Original Q:")+12;
    const auto units=active_?(aligned_?static_cast<double>(std::max(alignmentColumns_,row_.symbols.size()))+1.5:static_cast<double>(row_.trace->original->channels[0].size())):0.;
    const int width=viewport()->width();
    horizontalScrollBar()->setPageStep(std::max(1,width));horizontalScrollBar()->setSingleStep(40);
    horizontalScrollBar()->setRange(0,std::max(0,static_cast<int>(std::min<double>(std::numeric_limits<int>::max(),std::ceil(units*pixels_per_unit()+plot_left())))-width));
}
void TraceCanvas::scroll_to(double position){horizontalScrollBar()->setValue(static_cast<int>(std::clamp(position,0.,static_cast<double>(horizontalScrollBar()->maximum()))));}
void TraceCanvas::center_column(std::size_t column) {
    if(!active_)return;
    scroll_to(horizontalScrollBar()->value()+column_x(column)-viewport()->width()/2.);
}
void TraceCanvas::focus_column(std::size_t column,bool center) {
    if(!interacting_&&(!hasFocus()||column_!=column))insertionSample_.reset();
    if(column_==column&&!pickedCall_){if(center&&!insertionSample_)center_column(column);viewport()->update();return;}
    column_=column;pickedCall_.reset();if(center)center_column(column);viewport()->update();
}
void TraceCanvas::set_zoom(int percent) {
    const double center=coordinate_at(viewport()->width()/2.);
    zoom_=std::clamp(percent,25,400)/100.;update_scrollbar();
    scroll_to((center-origin())*pixels_per_unit()+plot_left()-viewport()->width()/2.);invalidate_render_cache();
}
void TraceCanvas::set_gain(int percent) {gain_=std::clamp(percent,10,1000)/100.;invalidate_render_cache();}
std::pair<double,double> TraceCanvas::visible_samples()const {
    if(!active_)return {0.,0.};
    const auto a=coordinate_at(0.),b=coordinate_at(viewport()->width());
    return {std::max(0.,raw_from_oriented(original(a))),std::max(0.,raw_from_oriented(original(b)))};
}
void TraceCanvas::resizeEvent(QResizeEvent* event) {QAbstractScrollArea::resizeEvent(event);update_scrollbar();invalidate_render_cache();}
void TraceCanvas::changeEvent(QEvent* event){QAbstractScrollArea::changeEvent(event);if(event->type()==QEvent::FontChange){update_scrollbar();invalidate_render_cache();}
    else if(event->type()==QEvent::PaletteChange)invalidate_render_cache();
}
void TraceCanvas::invalidate_render_cache(){renderDirty_=true;viewport()->update();}
void TraceCanvas::render_trace_layers() {
    const auto dpr=viewport()->devicePixelRatioF();
    traceLayer_=QPixmap(qCeil(viewport()->width()*dpr),qCeil(viewport()->height()*dpr));traceLayer_.setDevicePixelRatio(dpr);traceLayer_.fill(palette().color(QPalette::Base));
    currentLayer_=QPixmap(qCeil(viewport()->width()*dpr),qCeil(18*dpr));currentLayer_.setDevicePixelRatio(dpr);currentLayer_.fill(Qt::transparent);
    selectedLayer_=currentLayer_.copy();
    renderDirty_=false;
    QPainter painter(&traceLayer_);painter.setFont(font());
    if(!active_)return;
    painter.setRenderHint(QPainter::Antialiasing);
    const auto paper=palette().color(QPalette::Base);
    const auto nucleotideInk=[&](char symbol) {
        return alignment_residue_paint(symbol,palette_,ResidueDisplay::Letters,customColors_,paper).foreground;
    };
    const auto& traceData=*row_.trace->original;const bool reverse=row_.trace->reversed;
    const auto count=traceData.channels[0].size();const auto [first,last]=visible_samples();
    const int baseline=viewport()->height()-20,top=50;
    const double scale=std::max(1,baseline-top)/maximum_*gain_;
    auto x=[&](double sample){return sample_x(sample);};
    painter.setPen(palette().color(QPalette::Mid));painter.drawLine(0,baseline,viewport()->width(),baseline);
    const std::size_t begin=static_cast<std::size_t>(std::max(0.,std::floor(first)-1.));
    const std::size_t end=std::min(count,static_cast<std::size_t>(std::max(0.,std::ceil(last)+1.)));
    painter.save();painter.setClipRect(0,top,viewport()->width(),std::max(1,baseline-top));
    for(std::size_t channel=0;channel<4;++channel){
        const std::size_t signal=reverse?3-channel:channel; // A<->T and C<->G.
        const auto& values=traceData.channels[signal];
        const auto base=palette().color(QPalette::Base);
        auto ink=residue_ink("ACGT"[channel],palette_,&customColors_);
        if (base.lightness()<128) ink=on_dark(ink,base);
        painter.setPen(QPen(ink,1.1));
        if(aligned_){
            // Inverse-map each display pixel. Keep every original extremum in its interval.
            auto value=[&](double oriented){const auto a=static_cast<std::size_t>(std::floor(oriented)),b=std::min(a+1,count-1);const auto fraction=oriented-static_cast<double>(a);
                return values[reverse?count-1-a:a]*(1.-fraction)+values[reverse?count-1-b:b]*fraction;};
            QPainterPath path;bool started=false;
            for(int pixel=0;pixel<viewport()->width();++pixel){
                const auto left=coordinate_at(pixel);
                double a=raw_from_oriented(original(left)),b=raw_from_oriented(original(left+1./pixels_per_unit()));
                if(b<0.||a>static_cast<double>(count-1))continue;
                a=std::max(0.,a);b=std::min(static_cast<double>(count-1),b);
                const auto va=value(a),vb=value(b);double lo=std::min(va,vb),hi=std::max(va,vb);
                for(auto sample=static_cast<std::size_t>(std::ceil(a));sample<=static_cast<std::size_t>(std::floor(b));++sample){const auto v=values[reverse?count-1-sample:sample];lo=std::min(lo,static_cast<double>(v));hi=std::max(hi,static_cast<double>(v));}
                painter.drawLine(QPointF(pixel,baseline-hi*scale),QPointF(pixel,baseline-lo*scale));
                const QPointF point(pixel,baseline-vb*scale);if(!started){path.moveTo(point);started=true;}else path.lineTo(point);
            }painter.drawPath(path);
        }else if(zoom_>=1.){
            QPainterPath path;bool started=false;
            for(std::size_t display=begin;display<end;++display){const auto sample=reverse?count-1-display:display;
                const QPointF point(x(sample),baseline-values[sample]*scale);
                if(!started){path.moveTo(point);started=true;}else path.lineTo(point);
            }painter.drawPath(path);
        }else{
            // A min/max envelope retains narrow peaks when several samples share a pixel.
            for(int pixel=0;pixel<viewport()->width();++pixel){
                const auto a=std::min(count,static_cast<std::size_t>(std::max(0.,coordinate_at(pixel))));
                const auto b=std::min(count,std::max(a+1,static_cast<std::size_t>(std::max(0.,std::ceil(coordinate_at(pixel+1))))));
                if(a>=b)continue;
                std::int32_t lo=values[reverse?count-1-a:a],hi=lo;
                for(auto d=a+1;d<b;++d){const auto value=values[reverse?count-1-d:d];lo=std::min(lo,value);hi=std::max(hi,value);}
                painter.drawLine(QPointF(pixel,baseline-hi*scale),QPointF(pixel,baseline-lo*scale));
            }
        }
    }painter.restore();
    const auto& columns=originalColumns_;
    const auto rawA=raw_from_oriented(first),rawB=raw_from_oriented(last);
    auto it=std::lower_bound(traceData.peaks.begin(),traceData.peaks.end(),std::min(rawA,rawB));
    auto font=painter.font();font.setPointSize(9);painter.setFont(font);double previousQuality=-100.;
    // Every visible imported call is drawn, even if adjacent letters overlap.
    const auto start=static_cast<std::size_t>(it-traceData.peaks.begin());
    const auto finish=static_cast<std::size_t>(std::upper_bound(traceData.peaks.begin(),traceData.peaks.end(),std::max(rawA,rawB))-traceData.peaks.begin());
    for(std::size_t k=start;k<finish;++k){const auto call=reverse?finish-1-(k-start):k;const double px=x(traceData.peaks[call]);
        const char imported=reverse?trace_complement(traceData.calls[call]):traceData.calls[call];
        painter.setPen(nucleotideInk(imported));
        painter.drawText(QPointF(px-4,30),QString(QChar(imported)));
        if(!columns[call])painter.drawLine(QPointF(px-5,24),QPointF(px+5,24));
        if(!traceData.quality.empty()&&px-5>=previousQuality+4.){const auto quality=QString::number(traceData.quality[call]);previousQuality=px-5+QFontMetrics(font).horizontalAdvance(quality);painter.setPen(Qt::gray);painter.drawText(QPointF(px-5,45),quality);}
    }
    QPainter current(&currentLayer_);current.setFont(font);current.setRenderHint(QPainter::Antialiasing);
    QPainter selected(&selectedLayer_);selected.setFont(font);selected.setRenderHint(QPainter::Antialiasing);
    for(const auto& label:current_labels()){
        if(draggedOrdinal_&&label.column==currentColumns_[*draggedOrdinal_])continue;
        const auto px=aligned_?column_x(label.column):sample_x(label.sample);
        const QString symbol(QChar(label.symbol));
        const auto ink=nucleotideInk(label.symbol);
        current.setPen(ink);
        selected.setPen(selection_letter_ink(ink,paper));
        current.drawText(QPointF(px-4,12),symbol);
        selected.drawText(QPointF(px-4,12),symbol);
        if(label.edited) {
            current.drawLine(QPointF(px-4,15),QPointF(px+4,15));
            selected.drawLine(QPointF(px-4,15),QPointF(px+4,15));
        }
    }
    painter.setPen(palette().color(QPalette::Text));
    painter.drawText(5,viewport()->height()-4,QString("%1 · %2 strand").arg(aligned_?"Alignment columns (display warp)":"Original sample coordinates").arg(reverse?"reverse-complement":"forward"));
}
void TraceCanvas::paintEvent(QPaintEvent*) {
    const auto dpr=viewport()->devicePixelRatioF();
    if(renderDirty_||traceLayer_.size()!=QSize(qCeil(viewport()->width()*dpr),qCeil(viewport()->height()*dpr))||!qFuzzyCompare(traceLayer_.devicePixelRatioF(),dpr))render_trace_layers();
    QPainter painter(viewport());painter.drawPixmap(0,0,traceLayer_);if(!active_)return;
    painter.setRenderHint(QPainter::Antialiasing);auto labelFont=font();labelFont.setPointSize(9);painter.setFont(labelFont);
    QRectF selection;
    if(selectionWidth_){
        const auto first=column_x(selectionStart_);
        const auto last=column_x(selectionStart_+selectionWidth_-1);
        selection=QRectF(std::min(first,last)-6,0,std::max(12.,std::abs(last-first)+12.),17);
    }
    if (selection.isEmpty()) painter.drawPixmap(0,0,currentLayer_);
    else {
        const auto clip=selection.toAlignedRect();
        painter.save();
        painter.setClipRegion(QRegion(viewport()->rect()).subtracted(QRegion(clip)));
        painter.drawPixmap(0,0,currentLayer_);
        painter.restore();
        painter.save();
        painter.setClipRect(clip);
        painter.fillRect(clip,blue_?QColor(225,235,251):QColor(250,235,191));
        painter.drawPixmap(0,0,selectedLayer_);
        painter.restore();
    }
    if(draggedOrdinal_){
        const auto ordinal=*draggedOrdinal_;
        const double x=draggedSample_?sample_x(*draggedSample_):column_x(currentColumns_[ordinal]);
        const auto symbol=row_.symbols.text()[currentColumns_[ordinal]];
        const auto paper=palette().color(QPalette::Base);
        const auto ink=alignment_residue_paint(symbol,palette_,ResidueDisplay::Letters,customColors_,paper).foreground;
        painter.setPen(selection.contains(QPointF(x,12))?selection_letter_ink(ink,paper):ink);
        painter.drawText(QPointF(x-4,12),QString(QChar(symbol)));
    }
    const auto focus=position(column_);
    const double px=draggedSample_?sample_x(*draggedSample_):insertionSample_?sample_x(*insertionSample_):
        pickedCall_?sample_x(row_.trace->original->peaks[*pickedCall_]):column_x(column_);
    const bool solid=!insertionSample_&&(focus.originalCall||pickedCall_);
    painter.setPen(QPen(QColor(20,140,180),1.5,solid?Qt::SolidLine:Qt::DashLine));
    painter.drawLine(QPointF(px,0),QPointF(px,viewport()->height()-20));
    // Sticky row labels sit above residues, quality and caret graphics.
    painter.fillRect(QRect(0,0,labelGutter_,50),palette().color(QPalette::Base));painter.setPen(palette().color(QPalette::Text));
    painter.drawText(5,12,"Current:");painter.drawText(5,30,"Imported:");painter.drawText(5,45,"Original Q:");
}
std::vector<TraceCanvas::Label> TraceCanvas::current_labels()const {
    std::vector<Label> labels;if(!active_)return labels;
    const auto& link=*row_.trace;
    auto add=[&](std::size_t c,std::size_t ordinal,bool gap){const auto call=gap?-1:link.originalCalls[ordinal];const auto sample=gap?position(c).sample:currentSamples_[ordinal];const auto px=aligned_?column_x(c):sample_x(sample);
        if(px>=-5&&px<=viewport()->width()+5){const auto symbol=row_.symbols.text()[c];const bool inserted=!gap&&call<0;bool edited=inserted;
            if(!gap&&call>=0){const auto imported=link.reversed?trace_complement(link.original->calls[static_cast<std::size_t>(call)]):link.original->calls[static_cast<std::size_t>(call)];edited=std::toupper(static_cast<unsigned char>(symbol))!=std::toupper(static_cast<unsigned char>(imported));}
            labels.push_back({c,sample,symbol,inserted,edited});}};
    if(aligned_){const auto first=static_cast<std::size_t>(std::clamp(std::floor(coordinate_at(-5.)),0.,static_cast<double>(row_.symbols.size())));
        const auto last=static_cast<std::size_t>(std::clamp(std::ceil(coordinate_at(viewport()->width()+5.))+1.,0.,static_cast<double>(row_.symbols.size())));
        auto ordinal=static_cast<std::size_t>(std::lower_bound(currentColumns_.begin(),currentColumns_.end(),first)-currentColumns_.begin());
        for(auto c=first;c<last;++c){const bool gap=is_gap(row_.symbols.text()[c]);add(c,ordinal,gap);if(!gap)++ordinal;}
    }else{
        const auto first=coordinate_at(-5.),last=coordinate_at(viewport()->width()+5.);
        const auto begin=std::lower_bound(currentSamples_.begin(),currentSamples_.end(),first,[&](double sample,double value){return raw_from_oriented(sample)<value;});
        const auto end=std::upper_bound(begin,currentSamples_.end(),last,[&](double value,double sample){return value<raw_from_oriented(sample);});
        for(auto it=begin;it!=end;++it){const auto ordinal=static_cast<std::size_t>(it-currentSamples_.begin());add(currentColumns_[ordinal],ordinal,false);}
    }
    return labels;
}
void TraceCanvas::select_call(std::size_t call) {
    if(!active_)return;
    insertionSample_.reset();
    pickedCall_=call;viewport()->update();
    if(const auto column=trace_column(row_,call)){
        column_=*column;if(cell_requested)cell_requested(row_.id,*column);
    }else if(evidence_selected)evidence_selected(QString("Imported call %1 was deleted from the alignment; its original signal remains visible.").arg(static_cast<qulonglong>(call+1)));
}
void TraceCanvas::step_peak(int delta, unsigned secondary, unsigned displacement, bool excludeEdited) {
    if (!active_) return;
    const auto columns = multiple_peak_columns(row_, secondary, displacement, excludeEdited);
    if (columns.empty()) {
        if (evidence_selected) evidence_selected("No multiple peaks at the current thresholds in this trace.");
        return;
    }
    const auto next = std::upper_bound(columns.begin(), columns.end(), column_);
    const auto previous = std::lower_bound(columns.begin(), columns.end(), column_);
    const auto target = delta > 0 ? (next == columns.end() ? columns.front() : *next)
                                  : (previous == columns.begin() ? columns.back() : *std::prev(previous));
    insertionSample_.reset();
    focus_column(target);
    if (cell_requested) cell_requested(row_.id, target);
}

void TraceCanvas::step_call(int delta) {
    if(!active_)return;
    const auto& traceData=*row_.trace->original;const auto focus=position(column_);
    auto call=pickedCall_.value_or(focus.originalCall.value_or(static_cast<std::size_t>(std::lower_bound(traceData.peaks.begin(),traceData.peaks.end(),focus.sample)-traceData.peaks.begin())));
    const auto next=std::clamp<std::int64_t>(static_cast<std::int64_t>(call)+(row_.trace->reversed?-delta:delta),0,static_cast<std::int64_t>(traceData.calls.size()-1));
    select_call(static_cast<std::size_t>(next));scroll_to(horizontalScrollBar()->value()+sample_x(traceData.peaks[static_cast<std::size_t>(next)])-viewport()->width()/2.);
}
std::optional<std::size_t> TraceCanvas::column_at(double px)const {
    if(!active_)return {};
    const auto labels=current_labels();std::optional<std::size_t> best;double distance=std::numeric_limits<double>::max();
    for(const auto& label:labels){
        const auto delta=std::abs(column_x(label.column)-px);
        if(delta<=6.&&delta<distance){best=label.column;distance=delta;}
    }
    return best;
}
void TraceCanvas::select_sample(double sample,std::optional<std::size_t> deletedCall) {
    const double last=static_cast<double>(row_.trace->original->channels[0].size()-1);
    if(sample<0.||sample>last)return;
    const double oriented=raw_from_oriented(sample);
    // Alignment spacing can introduce small rounding errors when converting pixels back to samples.
    constexpr double tolerance=1e-7;
    const auto next=std::lower_bound(currentSamples_.begin(),currentSamples_.end(),oriented-tolerance,
        [this](double current,double target){return raw_from_oriented(current)<target;});
    const auto ordinal=static_cast<std::size_t>(next-currentSamples_.begin());
    if(next!=currentSamples_.end()&&std::abs(*next-sample)<=tolerance){
        insertionSample_.reset();
        pickedCall_.reset();
        column_=currentColumns_[ordinal];
        if(cell_requested)cell_requested(row_.id,column_);
        viewport()->update();
        return;
    }
    const double lo=ordinal?std::floor(raw_from_oriented(currentSamples_[ordinal-1]))+1.:0.;
    const double hi=next!=currentSamples_.end()?std::ceil(raw_from_oriented(*next))-1.:last;
    if(lo>hi)return;
    // Use the boundary before the next base, leaving any intervening alignment gaps in place.
    const auto boundary=next!=currentSamples_.end()?currentColumns_[ordinal]:
        currentColumns_.empty()?std::size_t{0}:currentColumns_.back()+1;
    const auto selected=static_cast<std::uint32_t>(raw_from_oriented(std::clamp(std::round(oriented),lo,hi)));
    pickedCall_.reset();
    column_=boundary;
    insertionSample_=selected;
    if(boundary_requested)boundary_requested(row_.id,boundary);
    if(evidence_selected){
        const auto evidence=deletedCall?QString("Deleted imported call %1 · ").arg(static_cast<qulonglong>(*deletedCall+1)):QString{};
        evidence_selected(evidence+QString("Insertion point · sample %1 · %2").arg(selected).arg(
            editable_?"Type a nucleotide to insert here":"Switch to Edit to insert here"));
    }
    viewport()->update();
}
void TraceCanvas::mousePressEvent(QMouseEvent* event) {
    if(!active_||event->button()!=Qt::LeftButton){QAbstractScrollArea::mousePressEvent(event);return;}
    const auto x=event->position().x(),y=event->position().y();
    if(x<labelGutter_&&y<50){event->accept();return;}
    interacting_=true;setFocus();
    if(y<18){
        const auto column=column_at(x);
        if(column&&!is_gap(row_.symbols.text()[*column])){
            pickedCall_.reset();insertionSample_.reset();
            column_=*column;
            if(editable_&&peak_moved){
                draggedOrdinal_=static_cast<std::size_t>(std::lower_bound(currentColumns_.begin(),currentColumns_.end(),*column)-currentColumns_.begin());
                dragStartX_=x;dragOffsetX_=column_x(*column)-x;
                invalidate_render_cache();
            }
            if(cell_requested)cell_requested(row_.id,*column);
            event->accept();return;
        }
    }
    const double sample=sample_at(x);
    if(y>=18&&y<50){
        const auto& peaks=row_.trace->original->peaks;
        const auto it=std::lower_bound(peaks.begin(),peaks.end(),sample);
        auto call=it==peaks.end()?peaks.size()-1:static_cast<std::size_t>(it-peaks.begin());
        auto distance=[&](std::size_t index){return std::abs(sample_x(peaks[index])-x);};
        if(call&&distance(call-1)<distance(call))--call;
        if(distance(call)<=6.){
            if(originalColumns_[call])select_call(call);
            else select_sample(peaks[call],call);
            event->accept();return;
        }
    }
    select_sample(sample);
    event->accept();
}
void TraceCanvas::mouseMoveEvent(QMouseEvent* event){
    if(draggedOrdinal_&&event->buttons().testFlag(Qt::LeftButton)){
        const double x=event->position().x();
        if(draggedSample_||std::abs(x-dragStartX_)>=2.)
            draggedSample_=bounded_trace_adjustment(*row_.trace,currentSamples_,*draggedOrdinal_,sample_at(x+dragOffsetX_));
        viewport()->update();
        event->accept();return;
    }QAbstractScrollArea::mouseMoveEvent(event);
}
void TraceCanvas::mouseReleaseEvent(QMouseEvent* event){
    if(event->button()!=Qt::LeftButton){QAbstractScrollArea::mouseReleaseEvent(event);return;}
    const auto ordinal=draggedOrdinal_;
    const auto x=event->position().x();
    const auto sample=ordinal&&(draggedSample_||std::abs(x-dragStartX_)>=2.)
        ?bounded_trace_adjustment(*row_.trace,currentSamples_,*ordinal,sample_at(x+dragOffsetX_))
        :std::optional<std::uint32_t>{};
    draggedOrdinal_.reset();draggedSample_.reset();
    if(ordinal){
        invalidate_render_cache();
        if(sample&&peak_moved)peak_moved(row_.id,*ordinal,*sample);
    }
    interacting_=false;
    event->accept();
}
bool TraceCanvas::viewportEvent(QEvent* event){
    if(event->type()==QEvent::UngrabMouse||event->type()==QEvent::Hide){
        interacting_=false;
        if(draggedOrdinal_){
            draggedOrdinal_.reset();draggedSample_.reset();
            invalidate_render_cache();
        }
    }
    return QAbstractScrollArea::viewportEvent(event);
}
void TraceCanvas::keyPressEvent(QKeyEvent* event){
    if(insertionSample_){
        switch(event->key()){
        case Qt::Key_Shift: case Qt::Key_Control: case Qt::Key_Alt:
        case Qt::Key_Meta: case Qt::Key_AltGr: case Qt::Key_CapsLock:
            event->accept();return;
        default:break;
        }
        const auto text=event->text().toLatin1();
        const bool command=(event->modifiers()&(Qt::ControlModifier|Qt::AltModifier|Qt::MetaModifier))!=Qt::NoModifier;
        if(!command&&text.size()==1&&is_nucleotide_symbol(text.front())&&!is_gap(text.front())){
            if(editable_&&insertion_base_typed){
                interacting_=true;
                insertion_base_typed(row_.id,column_,*insertionSample_,text.front());
                interacting_=false;
            }
            event->accept();return;
        }
        if(event->key()==Qt::Key_Delete||event->key()==Qt::Key_Backspace){event->accept();return;}
        insertionSample_.reset();viewport()->update();
    }
    if(active_&&key_requested&&(!pickedCall_||trace_column(row_,*pickedCall_))){key_requested(event);return;}
    QAbstractScrollArea::keyPressEvent(event);
}
void TraceCanvas::wheelEvent(QWheelEvent* event) {
    horizontalScrollBar()->setValue(horizontalScrollBar()->value()-(event->angleDelta().x()?event->angleDelta().x():event->angleDelta().y()));event->accept();
}
namespace {
struct PeakNavigation {
    QSettings settings{QSettings::defaultFormat(),QSettings::UserScope,"Kleiotide","Kleiotide"};
    int height, displacement;
    bool excludeEdited;

    PeakNavigation() {
        settings.beginGroup("peakNavigation");
        height=std::clamp(settings.value("height",60).toInt(),0,100);
        displacement=std::clamp(settings.value("displacement",20).toInt(),0,100);
        excludeEdited=settings.value("excludeEdited",false).toBool();
    }
};
}
ChromatogramPanel::ChromatogramPanel(QWidget* parent):QWidget(parent) {
    setObjectName("chromatogramPanel");auto* layout=new QVBoxLayout(this);layout->setContentsMargins(5,3,5,3);layout->setSpacing(3);
    auto* controls=new QHBoxLayout;choices_=new QComboBox(this);choices_->setObjectName("traceSequence");choices_->setMinimumWidth(180);choices_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    choices_->setPlaceholderText("Select a residue or choose a trace");
    controls->addWidget(new QLabel("Trace:",this));controls->addWidget(choices_,1);
    int callButtonHeight=0;
    for(const auto& [label,delta]:std::array<std::pair<const char*,int>,2>{{{"‹",-1},{"›",1}}}){
        auto* button=new QPushButton(label,this);
        button->setObjectName(delta<0?"previousImportedCall":"nextImportedCall");
        button->setMaximumWidth(30);
        button->setToolTip(delta<0?"Previous imported call":"Next imported call");
        connect(button,&QPushButton::clicked,this,[this,delta]{canvas_->step_call(delta);});
        controls->addWidget(button);
        callButtonHeight=std::max(callButtonHeight,button->sizeHint().height());
    }
    auto peakButton=[&](int direction) {
        auto* button=new QPushButton(this);
        button->setObjectName(direction<0?"previousDoublePeak":"nextDoublePeak");
        button->setToolTip(direction<0?"Previous double peak":"Next double peak");
        button->setAccessibleName(button->toolTip());
        button->setIconSize(QSize(18,18));
        button->setFixedSize(callButtonHeight,callButtonHeight);
        connect(button,&QPushButton::clicked,this,[this,direction]{
            const PeakNavigation options;
            canvas_->step_peak(direction,options.height,options.displacement,options.excludeEdited);
        });
        controls->addWidget(button);
        return button;
    };
    prevPeak_=peakButton(-1);
    nextPeak_=peakButton(1);
    peakSettings_=new QPushButton(this);
    auto* settings=peakSettings_;
    settings->setIconSize(QSize(18,18));
    settings->setAccessibleName("Multiple peak navigation settings");
    settings->setObjectName("peakNavigationSettings");
    settings->setToolTip("Change thresholds for navigating double, triple and quadruple peaks.");
    settings->setFixedSize(30,callButtonHeight);
    controls->addWidget(settings);
    connect(settings,&QPushButton::clicked,this,[this]{
        QDialog dialog(this);
        dialog.setWindowTitle("Multiple peak navigation");
        auto* form=new QFormLayout(&dialog);
        const auto percent=[&](int value,const QString& label,const QString& tip) {
            auto* box=new QSpinBox;
            box->setRange(0,100);
            box->setSuffix("%");
            box->setValue(value);
            box->setToolTip(tip);
            form->addRow(label,box);
            return box;
        };
        PeakNavigation options;
        auto* height=percent(options.height,"Minimum secondary peak height","Relative to the tallest peak at this call.");
        auto* shift=percent(options.displacement,"Maximum peak displacement","Distance between peak tops as a fraction of local base spacing.");
        auto* exclude=new QCheckBox("Exclude hand-edited bases");
        exclude->setChecked(options.excludeEdited);
        exclude->setToolTip("Skip manually edited calls when stepping between peaks.");
        form->addRow(exclude);
        form->addRow(new QLabel("Includes calls with two to four peaks. No bases are changed."));
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
        form->addRow(buttons);
        connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        if(dialog.exec()==QDialog::Accepted) {
            options.settings.setValue("height",height->value());
            options.settings.setValue("displacement",shift->value());
            options.settings.setValue("excludeEdited",exclude->isChecked());
        }
    });
    auto* zoom=new QSpinBox(this);zoom->setObjectName("traceZoom");zoom->setRange(25,400);zoom->setSingleStep(25);zoom->setValue(100);zoom->setSuffix("%");zoom->setToolTip("Horizontal trace zoom; original samples remain unchanged.");
    controls->addWidget(new QLabel("Zoom",this));controls->addWidget(zoom);
    gain_=new QSpinBox(this);auto* gain=gain_;gain->setObjectName("traceGain");gain->setRange(10,1000);gain->setSingleStep(10);gain->setValue(100);gain->setSuffix("%");gain->setToolTip("Adjust this chromatogram’s display gain. Each trace keeps its own gain in the session.");controls->addWidget(new QLabel("Gain",this));controls->addWidget(gain);
    auto* spacing=new QComboBox(this);spacing->setObjectName("traceSpacing");spacing->addItems({"Sample spacing","Alignment spacing"});
    spacing->setToolTip("Sample spacing shows original coordinates. Alignment spacing stretches/compresses display intervals to current alignment columns; original evidence stays unchanged.");controls->addWidget(spacing);
    connect(spacing,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int index){canvas_->set_alignment_spacing(index==1);});
    auto* close=panel_close(this,"trace","trace viewer");
    connect(close,&QToolButton::clicked,this,[this]{if(parentWidget())parentWidget()->hide();});
    controls->addWidget(close);
    layout->addLayout(controls);
    source_=new QLabel(this);source_->setTextFormat(Qt::PlainText);source_->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);source_->setObjectName("traceSource");source_->setTextInteractionFlags(Qt::TextSelectableByMouse);layout->addWidget(source_);
    canvas_=new TraceCanvas(this);layout->addWidget(canvas_,1);
    position_=new QLabel(this);position_->setObjectName("tracePosition");position_->setWordWrap(true);layout->addWidget(position_);
    connect(zoom,qOverload<int>(&QSpinBox::valueChanged),canvas_,&TraceCanvas::set_zoom);
    connect(gain,qOverload<int>(&QSpinBox::valueChanged),this,[this](int value){
        if (!gainKey_.isEmpty()) {
            if (value==100) gains_.remove(gainKey_);
            else gains_.insert(gainKey_,value);
        }
        canvas_->set_gain(value);
    });
    connect(choices_,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{
        choose_sequence(choices_->currentData().toULongLong());
        if (const auto* row=current_row()) { update_position(0);if (cell_requested) cell_requested(row->id,column_offset()); }
    });
    canvas_->cell_requested=[this](SequenceId id,std::size_t column){update_position(column);if(cell_requested)cell_requested(id,column+column_offset());};
    canvas_->key_requested=[this](QKeyEvent* event){if(key_requested)key_requested(event);};
    canvas_->setToolTip("In Edit, drag a Current call to move it. Click a deleted imported call or an open signal position and type a nucleotide to insert it there.");
    canvas_->evidence_selected=[this](const QString& text){position_->setText(text);};
    set_residue_palette(ResiduePalette::Classic);
}
void ChromatogramPanel::set_residue_palette(ResiduePalette palette,const CustomResidueColors& colors){
    canvas_->set_residue_palette(palette,colors);
    const auto ink=peakSettings_->palette().color(QPalette::ButtonText);
    QPixmap gear(54,54);
    gear.fill(Qt::transparent);
    QPainter painter(&gear);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(27,27);
    painter.scale(3,3);
    painter.setPen(QPen(ink,3));
    painter.drawEllipse(QPointF(0,0),4.6,4.6);
    for(int tooth=0;tooth<8;++tooth) {
        painter.drawLine(QPointF(0,5),QPointF(0,6.6));
        painter.rotate(45);
    }
    painter.end();
    peakSettings_->setIcon(QIcon(gear));

    const auto bases=palette_colors(palette,&colors);
    for(auto* button : {prevPeak_, nextPeak_}) {
        const bool previous=button==prevPeak_;
        QIcon icon;
        for(int scale : {1,2,3}) {
            QPixmap image(22*scale,22*scale);
            image.setDevicePixelRatio(scale);
            image.fill(Qt::transparent);
            QPainter paint(&image);
            paint.setRenderHint(QPainter::Antialiasing);
            const auto peak=[&](qreal x,const QColor& color) {
                QPainterPath path;
                path.moveTo(x-3.8,19.5);
                path.cubicTo(x-1.6,18.5,x-1.7,2.4,x,2.4);
                path.cubicTo(x+1.7,2.4,x+1.6,18.5,x+3.8,19.5);
                paint.setPen(QPen(color,1.9,Qt::SolidLine,Qt::RoundCap));
                paint.drawPath(path);
            };
            const qreal shift=previous?8:0;
            peak(5.5+shift,bases[3]);
            peak(9.0+shift,bases[1]);
            paint.setPen(QPen(ink,1.8,Qt::SolidLine,Qt::RoundCap,Qt::RoundJoin));
            if(previous)paint.drawPolyline(QPolygonF{{6,7.5},{2.5,11},{6,14.5}});
            else paint.drawPolyline(QPolygonF{{16,7.5},{19.5,11},{16,14.5}});
            paint.end();
            icon.addPixmap(image);
            icon.addPixmap(image,QIcon::Disabled);
        }
        button->setIcon(icon);
    }
}
bool ChromatogramPanel::has_traces()const {return choices_->count()!=0;}
const Sequence* ChromatogramPanel::current_row() const {
    return displayed_?&*displayed_:nullptr;
}
void ChromatogramPanel::set_document(Document* document) {
    if(document_==document&&document&&state_==document->state_id())return;
    const auto previous=canvas_->sequence_id();
    const auto column=canvas_->focused_column()+column_offset();
    const bool same=document_==document;
    if (!same) gains_.clear();
    document_=document;state_=document?document->state_id():0;
    displayed_.reset();
    {
        QSignalBlocker block(choices_);
        choices_->clear();traceChoices_.clear();
        std::size_t rowIndex=0;
        if (document) for (const auto& row : document->rows()) {
            ++rowIndex;
            if (!row.trace && row.traceSpans.empty()) continue;
            traceChoices_.insert(row.id,choices_->count());
            choices_->addItem(QString("%1 · %2").arg(rowIndex).arg(QString::fromStdString(row.name)),
                              QVariant::fromValue<qulonglong>(row.id));
        }
    }
    display_at(same?previous:0,column);
}
void ChromatogramPanel::display_at(SequenceId id,std::size_t column) {
    const auto* row=id && document_?document_->find_sequence(id):nullptr;
    const auto span=row?document_->trace_span(id,column):std::nullopt;
    {
        QSignalBlocker block(choices_);
        choices_->setCurrentIndex(span?traceChoices_.value(id,-1):-1);
    }
    if (!span) {
        span_.reset();displayed_.reset();update_row();
        if (row) source_->setText(document_->partitions().empty()?"No trace linked":"No trace linked in this partition");
        return;
    }
    if (!displayed_ || displayed_->id!=id || span_!=span) {
        displayed_=document_->trace_sequence(id,*span);
        span_=span;
        canvas_->set_alignment_columns(document_->partitions().empty()&&row->trace?document_->columns():span->width);
        update_row();
    }
}
void ChromatogramPanel::update_row() {
    const auto* row=current_row();canvas_->set_sequence(row);
    if(!row){gainKey_.clear();gain_->setEnabled(false);source_->clear();source_->setToolTip({});position_->clear();return;}
    const auto& traceData=*row->trace->original;
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(QByteArray::number(static_cast<qulonglong>(row->id)));
    hash.addData(QByteArray(1,'\0'));
    hash.addData(QByteArray::fromStdString(traceData.sourcePath));
    hash.addData(QByteArray(1,'\0'));
    hash.addData(QByteArray::fromStdString(traceData.sampleName));
    hash.addData(QByteArray(1,'\0'));
    hash.addData(QByteArray::fromStdString(traceData.calls));
    hash.addData(QByteArray::number(static_cast<qulonglong>(traceData.channels.front().size())));
    gainKey_=QString::fromLatin1(hash.result().toHex());
    {
        const QSignalBlocker blocker(gain_);
        gain_->setEnabled(true);
        gain_->setValue(gains_.value(gainKey_,100));
        canvas_->set_gain(gain_->value());
    }
    source_->setText(QString("%1 · %2 base calls · %3")
        .arg(QFileInfo(QString::fromUtf8(traceData.sourcePath.c_str())).fileName()).arg(static_cast<qulonglong>(traceData.calls.size()))
        .arg(row->trace->reversed?"reverse complement":"forward"));
    if (const auto id=document_->partition_at(column_offset()))
        for (const auto& part:document_->partitions()) if (part.id==id)
            source_->setText(QString::fromStdString(part.name)+" · "+source_->text());
    source_->setToolTip(QString::fromUtf8(traceData.sourcePath.c_str())+"\nSample: "+QString::fromUtf8(traceData.sampleName.c_str())+QString("\nImported ABIF call/peak set: %1\nSignal samples are amplitude measurements in each of the four channels.\nSave a .kleio session to retain traces; FASTA export stores sequence text only.").arg(traceData.callSet));
    update_position(canvas_->focused_column());
}
QJsonObject ChromatogramPanel::gain_state() const {
    QJsonObject state;
    for (auto it=gains_.cbegin();it!=gains_.cend();++it) state.insert(it.key(),it.value());
    return state;
}
void ChromatogramPanel::restore_gains(const QJsonObject& state) {
    gains_.clear();
    for (auto it=state.begin();it!=state.end();++it) {
        const auto value=it.value().toInt(100);
        if (it.key().size()==64 && value>=10 && value<=1000 && value!=100) gains_.insert(it.key(),value);
    }
    if (displayed_) update_row();
}
void ChromatogramPanel::update_position(std::size_t column) {
    if(current_row()){canvas_->focus_column(column,false);position_->setText(position_text(canvas_->position(column),column));}
}
void ChromatogramPanel::choose_sequence(SequenceId id) {
    const auto* row=id&&document_?document_->find_sequence(id):nullptr;
    const auto start=row&&!row->traceSpans.empty()?row->traceSpans.front().start:0;
    display_at(id,start);
}
void ChromatogramPanel::follow_selection(const std::vector<SequenceId>& ids,std::optional<std::size_t> column) {
    const auto current=canvas_->sequence_id();
    const auto eligible=[&](SequenceId id) {
        return column && document_ && document_->find_sequence(id) && document_->trace_span(id,*column);
    };
    SequenceId next=0;
    if (std::find(ids.begin(),ids.end(),current)!=ids.end() && eligible(current)) next=current;
    else for (auto id : ids) if (eligible(id)) { next=id;break; }
    display_at(next?next:ids.size()==1?ids.front():0,column.value_or(0));
    if (next) {
        const auto local=std::clamp(*column,span_->start,span_->start+span_->width)-span_->start;
        update_position(local);
        if (!canvas_->interaction_active()) canvas_->center_column(local);
    }
}
void ChromatogramPanel::preview_name(SequenceId id,std::size_t column) {
    if (const auto* row=document_?document_->find_sequence(id):nullptr;row && row->trace)
        column=std::min(column,row->symbols.size());
    follow_selection({id},column);
    set_alignment_selection(0,0,false);
}
void ChromatogramPanel::set_alignment_selection(std::size_t start,std::size_t width,bool blue) {
    if (!span_ || !width) { canvas_->set_selection(0,0,false);return; }
    const auto first=std::max(start,span_->start),last=std::min(start+width,span_->start+span_->width);
    canvas_->set_selection(first-span_->start,last>first?last-first:0,blue);
}
void ChromatogramPanel::follow_viewport(std::size_t begin,std::size_t end) {
    if (!canvas_->sequence_id() || !span_ || begin>=end || canvas_->interaction_active()) return;
    begin=std::max(begin,span_->start);end=std::min(end,span_->start+span_->width);
    if (begin>=end) return;
    const auto focus=canvas_->focused_column()+span_->start;
    canvas_->center_column((focus>=begin&&focus<end?focus:begin+(end-begin)/2)-span_->start);
}
}
