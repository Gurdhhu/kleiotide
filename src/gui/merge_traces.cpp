#include "gui/merge_traces.hpp"
#include "core/chromatogram.hpp"
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <algorithm>
#include <cmath>

namespace kleiotide {
MergeTraces::MergeTraces(QWidget* parent):QAbstractScrollArea(parent) {
    setObjectName("mergeTraces");
    setMinimumWidth(178);
    setMaximumWidth(320);
    setToolTip("Original signal near the selected conflict. Each trace is scaled separately. "
               "The center line estimates the position for a gap or an unmapped call.");
    connect(verticalScrollBar(),&QScrollBar::valueChanged,viewport(),qOverload<>(&QWidget::update));
}

void MergeTraces::show_column(const MergePlan& plan, std::optional<std::size_t> column,
                              ResiduePalette colors, const CustomResidueColors& custom) {
    colors_=colors;
    custom_=custom;
    snippets_.clear();
    bool hasTraces=false;
    for(const auto& read:plan.alignment) {
        const auto& row=plan.source->sequence(read.id);
        if(!row.trace && row.traceSpans.empty())continue;
        hasTraces=true;
        if(!column || *column>=read.symbols.size())continue;
        const auto col=*column;
        std::shared_ptr<const TraceLink> link;
        std::size_t ordinal=0;
        if(plan.settings.mode==MergeMode::ExactOverlap) {
            // Placement strips the old gaps and inserts its own. Only the
            // order of non-gap calls is shared with the source trace.
            if(col<read.begin || col>=read.end)continue;
            for(std::size_t i=read.begin;i<col;++i)
                if(!is_gap(read.symbols[i]))++ordinal;
            link=row.trace;
            // A flattened alignment may still have independent trace spans.
            for(const auto& span:row.traceSpans) {
                const auto first=row.symbols.residue_rank(span.start);
                const auto last=row.symbols.residue_rank(span.start+span.width);
                if(ordinal>=first && ordinal<last) {
                    link=span.link;
                    ordinal-=first;
                    break;
                }
            }
        } else {
            const auto span=plan.source->trace_span(read.id,col);
            if(!span || col<span->start || col-span->start>=span->width)continue;
            link=span->link;
            ordinal=row.symbols.residue_rank(col)-row.symbols.residue_rank(span->start);
        }
        if(!link || !link->original || link->originalCalls.empty() || link->original->peaks.empty())continue;
        const bool gap=is_gap(read.symbols[col]);
        const auto positions=trace_sample_positions(*link);
        if(ordinal>=positions.size() || (gap && !ordinal))continue;
        const auto center=gap?(positions[ordinal-1]+positions[ordinal])/2:positions[ordinal];
        const auto& peaks=link->original->peaks;
        const auto near=std::size_t(std::lower_bound(peaks.begin(),peaks.end(),center)-peaks.begin());
        const auto left=near>3?near-3:0;
        const auto right=std::min(near+3,peaks.size()-1);
        const double radius=right>left?std::max(3.,3.5*(peaks[right]-peaks[left])/double(right-left)):12.;
        QString call=gap?QString("Gap"):QString(QChar::fromLatin1(read.symbols[col]));
        if(!gap) {
            const auto original=link->originalCalls[ordinal];
            if(original>=0 && std::size_t(original)<link->original->quality.size())
                call+=QString(" · orig. Q%1").arg(int(link->original->quality[original]));
            if(!trace_sample_anchor(*link,ordinal))call+=" (estimated)";
        }
        snippets_.push_back({call+"   "+QString::fromStdString(row.name),link,center,radius});
    }
    emptyText_=column?"No linked trace at this column":"Select a conflict to inspect traces";
    setVisible(hasTraces);
    verticalScrollBar()->setValue(0);
    update_range();
    viewport()->update();
}

int MergeTraces::row_height() const { return fontMetrics().height()+82; }
void MergeTraces::update_range() {
    verticalScrollBar()->setPageStep(viewport()->height());
    verticalScrollBar()->setRange(0,std::max(0,int(snippets_.size())*row_height()-viewport()->height()));
}
void MergeTraces::resizeEvent(QResizeEvent* event) {
    QAbstractScrollArea::resizeEvent(event);
    update_range();
}

void MergeTraces::paintEvent(QPaintEvent*) {
    QPainter painter(viewport());
    const auto paper=palette().color(QPalette::Base);
    painter.fillRect(viewport()->rect(),paper);
    painter.setRenderHint(QPainter::Antialiasing);
    const int width=viewport()->width();
    if(snippets_.empty()) {
        painter.setPen(palette().color(QPalette::Text));
        painter.drawText(viewport()->rect().adjusted(6,0,-6,0),Qt::AlignCenter|Qt::TextWordWrap,emptyText_);
        return;
    }
    const int offset=verticalScrollBar()->value();
    for(int row=offset/row_height();row<int(snippets_.size());++row) {
        const int y=row*row_height()-offset;
        if(y>=viewport()->height())break;
        const auto& snippet=snippets_[row];
        const auto& channels=snippet.link->original->channels;
        const auto begin=std::size_t(std::max(0.,std::floor(snippet.center-snippet.radius)));
        const auto end=std::min(channels[0].size(),std::size_t(std::ceil(snippet.center+snippet.radius))+1);
        const int top=y+fontMetrics().height()+6, bottom=y+row_height()-5;
        painter.fillRect(0,y,width,top-y-2,palette().color(QPalette::AlternateBase));
        painter.setPen(palette().color(QPalette::Text));
        painter.drawText(5,top-5-fontMetrics().descent(),fontMetrics().elidedText(snippet.label,Qt::ElideRight,width-10));
        painter.setPen(QPen(palette().color(QPalette::Text),1,Qt::DashLine));
        painter.drawLine(width/2,top,width/2,bottom);
        double maximum=1;
        for(const auto& channel:channels)
            for(auto i=begin;i<end;++i)maximum=std::max(maximum,double(channel[i]));
        const double scale=(snippet.link->reversed?-1:1)*width/(2*snippet.radius);
        for(std::size_t channel=0;channel<4;++channel) {
            const auto& signal=channels[snippet.link->reversed?3-channel:channel];
            const auto color=alignment_residue_paint("ACGT"[channel],colors_,ResidueDisplay::Letters,custom_,paper).foreground;
            painter.setPen(QPen(color,1.4));
            QPainterPath curve;
            for(auto i=begin;i<end;++i) {
                const double x=width*.5+(double(i)-snippet.center)*scale;
                const double level=bottom-(bottom-top)*std::max(0.,double(signal[i]))/maximum;
                if(i==begin)curve.moveTo(x,level);
                else curve.lineTo(x,level);
            }
            painter.drawPath(curve);
        }
    }
}
}
