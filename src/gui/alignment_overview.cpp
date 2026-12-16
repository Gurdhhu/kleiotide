#include "gui/alignment_overview.hpp"
#include "gui/panel_close.hpp"
#include "gui/alignment_view.hpp"
#include <QElapsedTimer>
#include <QHelpEvent>
#include <QMouseEvent>
#include <QPainter>
#include <QToolTip>
#include <algorithm>
#include <cmath>
#include <limits>
namespace kleiotide {
namespace {
QString colorExplanation(bool accessible){
    if(accessible)return QStringLiteral("Color: conserved column (dark purple) to variable (yellow), gray = no information");
    return QStringLiteral("Color: conserved column (blue) -> variable (orange), gray = no information");
}
QColor color(const OverviewBin& bin, bool accessible){
    if(!bin.hasInformation)return QColor(166,174,181);
    if (accessible) {
        if(bin.conservation>=1.0-1e-12)return QColor("#440154");
        if(bin.conservation>=.9)return QColor("#3b528b");
        if(bin.conservation>=.75)return QColor("#21918c");
        if(bin.conservation>=.6)return QColor("#5ec962");
        return QColor("#fde725");
    }
    // Majority fraction: 25% (four equally frequent bases) through 100%.
    if(bin.conservation>=1.0-1e-12)return QColor(38,93,151);
    if(bin.conservation>=.9)return QColor(77,141,182);
    if(bin.conservation>=.75)return QColor(140,178,180);
    if(bin.conservation>=.6)return QColor(239,181,78);
    return QColor(255,128,0);
}
}
AlignmentOverview::AlignmentOverview(AlignmentView* view,QWidget* parent):QWidget(parent),view_(view){
    closeButton_=panel_close(this,"overview","alignment overview");
    connect(closeButton_,&QToolButton::clicked,this,[this]{if(parentWidget())parentWidget()->hide();});
    update_palette();
    setObjectName("alignmentOverview");setMinimumHeight(65);setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Preferred);setMouseTracking(true);
    debounce_.setSingleShot(true);debounce_.setInterval(150);work_.setInterval(4);
    connect(&debounce_,&QTimer::timeout,this,[this]{begin_scan();});
    connect(&work_,&QTimer::timeout,this,[this]{advance_scan();});
}
void AlignmentOverview::update_palette(){
    const auto palette=view_->residue_palette();
    const bool active=palette==ResiduePalette::OkabeIto || palette==ResiduePalette::TolBright || palette==ResiduePalette::HighContrast;
    setToolTip("Height = % non-gap symbols; "+colorExplanation(active)+". Nucleotide rows only; proteins and masks are excluded.");
    if(active==accessible_)return;
    accessible_=active;
    rebuild_plot();
    update();
}
void AlignmentOverview::set_document(const Document* document){
    if(document_!=document){work_.stop();debounce_.stop();document_=document;requested_=std::numeric_limits<std::uint64_t>::max();scan_.reset();bins_.clear();plot_=QPixmap{};}
    refresh();
}
void AlignmentOverview::set_limits(std::size_t workspace,int delayMs){
    debounce_.setInterval(delayMs);if(workspace==workspace_)return;
    workspace_=workspace;scan_.reset();requested_=std::numeric_limits<std::uint64_t>::max();refresh();
}
void AlignmentOverview::refresh(){
    if(!document_)return;
    const int minimum=document_->partitions().empty()?65:85;
    if(minimumHeight()!=maximumHeight() && minimumHeight()!=minimum) setMinimumHeight(minimum);
    if(requested_!=document_->content_id()){
        requested_=document_->content_id();work_.stop();
        if(!scan_||!scan_->update(*document_))scan_.reset();
        bins_.clear();plot_=QPixmap{};error_.clear();debounce_.start();
    }
    if(plot_.isNull())rebuild_plot();
    update();
}
bool AlignmentOverview::ready()const{return document_&&scan_&&scan_->complete()&&scan_->revision()==document_->content_id();}
void AlignmentOverview::begin_scan(){
    if(!document_)return;
    try{if(!scan_)scan_=std::make_unique<OverviewScan>(*document_,workspace_);work_.start();advance_scan();}
    catch(const std::exception&e){error_=QString::fromUtf8(e.what());work_.stop();update();}
}
void AlignmentOverview::advance_scan(){
    if(!document_||!scan_)return;
    if(scan_->revision()!=document_->content_id()){refresh();return;}
    try{
        QElapsedTimer timer;timer.start();
        do{if(scan_->step(*document_,4096)){work_.stop();rebuild_plot();break;}}while(timer.nsecsElapsed()<2000000);
    }catch(const std::exception&e){work_.stop();error_=QString::fromUtf8(e.what());}
    update();
}
QRect AlignmentOverview::plot_rect()const{
    const int heading=document_&&!document_->partitions().empty()?20:0;
    return QRect(10,26+heading,std::max(1,width()-20),std::max(1,height()-47-heading));
}
void AlignmentOverview::rebuild_plot(){
    if(!ready())return;
    const auto rect=plot_rect();bins_=scan_->bins(static_cast<std::size_t>(rect.width()));dpr_=devicePixelRatioF();
    plot_=QPixmap(static_cast<int>(std::ceil(rect.width()*dpr_)),static_cast<int>(std::ceil(rect.height()*dpr_)));plot_.setDevicePixelRatio(dpr_);
    plotBackground_=palette().color(QPalette::Base);plot_.fill(plotBackground_);
    QPainter p(&plot_);
    const int barBottom=rect.height()-11;
    for(std::size_t i=0;i<bins_.size();++i){
        const int x=static_cast<int>(i*static_cast<std::size_t>(rect.width())/bins_.size()),end=static_cast<int>((i+1)*static_cast<std::size_t>(rect.width())/bins_.size());
        const int height=qRound(bins_[i].residues*barBottom);const auto c=color(bins_[i],accessible_);
        if(height)p.fillRect(x,barBottom-height,std::max(1,end-x),height,c);
        p.fillRect(x,barBottom+4,std::max(1,end-x),6,c); // Gray baseline also identifies empty columns.
    }
}
void AlignmentOverview::resizeEvent(QResizeEvent*event){QWidget::resizeEvent(event);
    closeButton_->move(width()-25,1);
    rebuild_plot();}
void AlignmentOverview::paintEvent(QPaintEvent*){
    QPainter p(this);p.fillRect(rect(),palette().color(QPalette::Window));
    auto f=font();f.setPointSize(9);p.setFont(f);p.setPen(palette().color(QPalette::WindowText));
    p.drawText(QRect(10,2,width()-38,20),Qt::AlignVCenter,"Alignment overview · Height = % non-gap symbols · "+colorExplanation(accessible_));
    const auto area=plot_rect();p.fillRect(area,palette().color(QPalette::Base));
    if(ready()){
        if(!qFuzzyCompare(dpr_,devicePixelRatioF())||plotBackground_!=palette().color(QPalette::Base))rebuild_plot();
        p.drawPixmap(area.topLeft(),plot_);
    }else if(document_&&document_->columns()){
        const auto text=error_.isEmpty()?QString("Calculating overview… %1%").arg(scan_?qRound(scan_->progress()*100):0):"Overview unavailable: "+error_;
        p.drawText(area,Qt::AlignCenter,text);
    }else p.drawText(area,Qt::AlignCenter,"Open sequences to see the alignment overview");
    if(document_&&document_->columns()){
        const auto [begin,end]=view_->visible_column_range();const double scale=static_cast<double>(area.width())/document_->columns();
        const int x=area.left()+static_cast<int>(begin*scale),finish=area.left()+static_cast<int>(std::ceil(end*scale));
        const QRect viewport(x,area.top(),std::max(6,finish-x),area.height());
        if(!accessible_)p.fillRect(viewport,QColor(0,220,255,38));
        p.setPen(QPen(Qt::white,5));p.drawRect(viewport.adjusted(2,2,-2,-2));
        p.setPen(QPen(accessible_?QColor(Qt::black):QColor(0,90,180),3));p.drawRect(viewport.adjusted(2,2,-2,-2));
        std::optional<std::pair<std::size_t,std::size_t>> selected;
        if(const auto& fragment=view_->fragment())selected=std::pair{fragment->start,fragment->start+fragment->width};
        else if(const auto caret=view_->caret())selected=std::pair{caret->second,caret->second+1};
        if(selected && selected->second>selected->first){
            const auto center=[&](std::size_t col){
                return std::clamp(area.left()+(std::min(col,document_->columns()-1)+0.5)*scale,
                                  double(area.left()),double(area.right()));
            };
            const double left=center(selected->first), right=center(selected->second-1);
            const double y=area.top(), tip=y+8;
            p.save();
            p.setRenderHint(QPainter::Antialiasing);
            p.setPen(QPen(Qt::white,1.5,Qt::SolidLine,Qt::FlatCap,Qt::MiterJoin));
            p.setBrush(accessible_?QColor("#9a004d"):QColor("#cb1827"));
            if(selected->second-selected->first==1){
                p.drawPolygon(QPolygonF{QPointF(left-5,y-2),QPointF(left+5,y-2),QPointF(left,tip)});
            }else{
                const double wing=std::min(3.0,(right-left)/2);
                p.drawPolygon(QPolygonF{QPointF(left-3,y-2),QPointF(right+3,y-2),
                    QPointF(right,tip),QPointF(right-wing,y+2),QPointF(left+wing,y+2),QPointF(left,tip)});
            }
            p.restore();
        }
        p.setPen(palette().color(QPalette::WindowText));p.drawText(QRect(10,area.bottom()+2,width()-20,18),Qt::AlignLeft|Qt::AlignVCenter,QString("1  ·  Click or drag to navigate  ·  Viewing %1–%2").arg(static_cast<qulonglong>(begin+1)).arg(static_cast<qulonglong>(end)));
        p.drawText(QRect(10,area.bottom()+2,width()-20,18),Qt::AlignRight|Qt::AlignVCenter,QString::number(static_cast<qulonglong>(document_->columns())));
    }
    if (document_ && document_->columns() && !document_->partitions().empty()) {
        std::size_t start=0;
        const auto divider=palette().color(QPalette::Base).lightness()<128?QColor("#9ecdf5"):QColor(29,78,108);
        const auto x_at=[&](std::size_t column){
            return area.left()+static_cast<int>(static_cast<double>(column)*area.width()/document_->columns());
        };
        const auto active=view_->caret_partition();
        const auto labelFont=p.font();
        for (const auto& part : document_->partitions()) {
            const auto x=x_at(start);
            if (start) {
                p.setPen(QPen(divider,2));
                p.drawLine(x,area.top()-5,x,area.bottom());
            }
            start+=part.width;
            auto font=labelFont;
            font.setBold(active==part.id);
            p.setFont(font);
            const QFontMetrics metrics(font);
            const int available=x_at(start)-x-5;
            const auto title=metrics.elidedText(QString::fromStdString(part.name),Qt::ElideRight,std::max(0,available-3));
            if (!title.isEmpty()) {
                const QRect badge(x+3,area.top()-19,metrics.horizontalAdvance(title)+4,14);
                p.fillRect(badge,active==part.id?QColor(29,78,108):QColor(219,233,242));
                p.setPen(active==part.id?Qt::white:QColor(29,78,108));p.drawText(badge.adjusted(2,0,0,0),Qt::AlignVCenter,title);
            }
        }
    }
}
void AlignmentOverview::navigate(const QPoint& point){
    if(!document_||!document_->columns())return;
    const auto area=plot_rect();const double fraction=static_cast<double>(std::clamp(point.x()-area.left(),0,area.width()-1))/std::max(1,area.width()-1);
    view_->navigate_to(static_cast<std::size_t>(fraction*(document_->columns()-1)));update();
}
void AlignmentOverview::mousePressEvent(QMouseEvent* event){
    if(event->button()==Qt::LeftButton&&plot_rect().contains(event->position().toPoint())){
        navigationDrag_=true;
        QToolTip::hideText();
        navigate(event->position().toPoint());
        event->accept();
    }else QWidget::mousePressEvent(event);
}
void AlignmentOverview::mouseMoveEvent(QMouseEvent*event){
    if(navigationDrag_&&event->buttons().testFlag(Qt::LeftButton)){navigate(event->position().toPoint());event->accept();return;}
    finish_navigation();
    show_tooltip(event->position().toPoint(),event->globalPosition().toPoint());
}
void AlignmentOverview::mouseReleaseEvent(QMouseEvent* event){
    if(navigationDrag_&&event->button()==Qt::LeftButton){
        navigate(event->position().toPoint());
        finish_navigation();
        event->accept();
    }else QWidget::mouseReleaseEvent(event);
}
void AlignmentOverview::finish_navigation(){
    if(!navigationDrag_)return;
    navigationDrag_=false;
}
bool AlignmentOverview::event(QEvent* event){
    if(event->type()==QEvent::UngrabMouse||event->type()==QEvent::Hide)finish_navigation();
    if(event->type()==QEvent::ToolTip){auto* help=static_cast<QHelpEvent*>(event);show_tooltip(help->pos(),help->globalPos());event->accept();return true;}
    if(event->type()==QEvent::Leave)QToolTip::hideText();
    return QWidget::event(event);
}
void AlignmentOverview::show_tooltip(const QPoint& point,const QPoint& global){
    const auto area=plot_rect();
    if(document_ && !document_->partitions().empty() && area.left()<=point.x() && point.x()<=area.right()
       && point.y()>=area.top()-20 && point.y()<area.top()){
        const auto column=static_cast<std::size_t>((point.x()-area.left())*static_cast<double>(document_->columns())/area.width());
        const auto id=document_->partition_at(column);
        for(const auto& part:document_->partitions()) if(id==part.id){
            QToolTip::showText(global,QString::fromStdString(part.name).toHtmlEscaped(),this);
            return;
        }
    }
    if(ready()&&area.contains(point)&&!bins_.empty()){
        const auto index=std::min(bins_.size()-1,static_cast<std::size_t>(point.x()-area.left())*bins_.size()/static_cast<std::size_t>(area.width()));const auto&bin=bins_[index];
        const auto conservation=bin.hasInformation?QString("%1%").arg(bin.conservation*100,0,'f',1):QString("No information");
        QToolTip::showText(global,QString("Columns %1–%2\nNon-gap symbols: %3%\nColumn conservation: %4\nIUPAC calls vote equally for their possible bases.\nN, gaps and unknown ? do not vote; protein and mask rows are excluded.")
            .arg(static_cast<qulonglong>(bin.begin+1)).arg(static_cast<qulonglong>(bin.end)).arg(bin.residues*100,0,'f',1).arg(conservation),this,area,30000);
    }else QToolTip::showText(global,toolTip(),this);
}
}
