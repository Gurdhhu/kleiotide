#include "gui/file_output.hpp"
#include "gui/merge_dialog.hpp"
#include "gui/main_window.hpp"
#include "gui/alignment_view.hpp"
#include <QCheckBox>
#include <QApplication>
#include <QClipboard>
#include <QAbstractScrollArea>
#include <QPainter>
#include <QMouseEvent>
#include <QScrollBar>
#include <QScrollArea>
#include <QScreen>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFontDatabase>
#include <QFormLayout>
#include <QFrame>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTableWidget>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <atomic>
#include <limits>
namespace kleiotide {
namespace {
QString text(const std::string& value){return QString::fromUtf8(value.data(),static_cast<qsizetype>(value.size()));}
struct Preview {MergePlan plan;QString error;};
// Paint visible cells only; long previews do not create a widget per residue.
class MergeAlignmentPreview final:public QAbstractScrollArea {
public:
    MergeAlignmentPreview(QWidget* parent):QAbstractScrollArea(parent){
        setObjectName("mergeAlignment");viewport()->setMouseTracking(true);setToolTip("Drag the vertical divider to resize sequence names.");setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));setMinimumHeight(0);
        connect(horizontalScrollBar(),&QScrollBar::valueChanged,viewport(),qOverload<>(&QWidget::update));
        connect(verticalScrollBar(),&QScrollBar::valueChanged,viewport(),qOverload<>(&QWidget::update));
    }
    void show_plan(const MergeContig* plan,const Document* source){plan_=plan;source_=source;resize_ranges();fit_height();updateGeometry();if(parentWidget()&&parentWidget()->layout()){parentWidget()->layout()->invalidate();parentWidget()->layout()->activate();}viewport()->update();}

protected:
    void mousePressEvent(QMouseEvent* e)override{if(e->button()==Qt::LeftButton&&std::abs(int(e->position().x())-nameWidth_)<=7){dragging_=true;e->accept();return;}QAbstractScrollArea::mousePressEvent(e);}
    void mouseMoveEvent(QMouseEvent* e)override{if(dragging_){nameWidth_=std::clamp(int(e->position().x()),80,std::max(80,viewport()->width()-60));resize_ranges();fit_height();viewport()->update();}viewport()->setCursor(dragging_||std::abs(int(e->position().x())-nameWidth_)<=7?Qt::SplitHCursor:Qt::ArrowCursor);}
    void mouseReleaseEvent(QMouseEvent* e)override{dragging_=false;QAbstractScrollArea::mouseReleaseEvent(e);}
    void resizeEvent(QResizeEvent* e)override{QAbstractScrollArea::resizeEvent(e);resize_ranges();QTimer::singleShot(0,this,[this]{fit_height();});}
    void paintEvent(QPaintEvent*)override{
        QPainter p(viewport());p.fillRect(viewport()->rect(),Qt::white);if(!plan_||!source_)return;
        p.setFont(font());const auto fm=fontMetrics();const int cell=std::max(1,fm.horizontalAdvance('M')),line=fm.height()+6,names=nameWidth_;
        const auto first=std::size_t(horizontalScrollBar()->value());const auto end=std::min(plan_->symbols.size(),first+std::size_t(std::max(0,viewport()->width()-names)/cell+1));
        p.setPen(Qt::darkGray);p.drawText(4,line-fm.descent(),"Result column");
        for(auto c=first;c<end;++c)if((c+1)%10==0)p.drawText(names+int(c-first)*cell,line-fm.descent(),QString::number(c+1));
        const auto firstColumnLabel=QString::number(first+1);const int labelWidth=fm.horizontalAdvance(firstColumnLabel)+12;p.fillRect(names,0,labelWidth,line,Qt::white);p.setPen(Qt::darkGray);p.drawText(names+4,line-fm.descent(),firstColumnLabel);
        const auto top=std::size_t(verticalScrollBar()->value());const auto bottom=std::min(plan_->alignment.size()+1,top+std::size_t(std::max(0,viewport()->height()/line)));
        for(auto row=top;row<bottom;++row){
            const int y=int(row-top+1)*line;const auto label=row?text(source_->sequence(plan_->alignment[row-1].id).name):QString("Merged result");
            p.fillRect(0,y,names,line,QColor(row?"#ffffff":"#dcebdc"));p.setPen(Qt::black);p.drawText(QRect(4,y,names-8,line),Qt::AlignVCenter,fm.elidedText(label,Qt::ElideRight,names-8));
            p.save();p.setClipRect(QRect(names,y,viewport()->width()-names,line));
            for(auto c=first;c<end;++c){
                const int x=names+int(c-first)*cell;
                const auto conflict=std::lower_bound(plan_->conflicts.begin(),plan_->conflicts.end(),c,[](const auto& item,std::size_t column){return item.column<column;});
                if(conflict!=plan_->conflicts.end()&&conflict->column==c)p.fillRect(x,y,cell,line,QColor(conflict->resolvedByQuality?"#fff030":"#ffc5cd"));
                char symbol=plan_->symbols[c];
                if(row){const auto& read=plan_->alignment[row-1];symbol=c>=read.begin&&c<read.end?read.symbols[c]:' ';}
                p.setPen(Qt::black);p.drawText(x,y+line-fm.descent()-3,QString(QChar::fromLatin1(symbol)));
            }p.restore();
        }p.setPen(QColor("#657589"));p.drawLine(names-1,0,names-1,viewport()->height());
    }
private:
    int nameWidth_=180;bool dragging_=false;
    void fit_height(){
        const auto fm=fontMetrics();const auto rows=plan_?plan_->alignment.size()+2:std::size_t(1);
        const bool horizontal=plan_&&plan_->symbols.size()>std::size_t(std::max(1,(viewport()->width()-nameWidth_)/std::max(1,fm.horizontalAdvance('M'))));
        const int wanted=int(std::min<std::size_t>(rows,6))*(fm.height()+6)+2*frameWidth()+2+(horizontal?horizontalScrollBar()->sizeHint().height():0);
        if(minimumHeight()!=wanted)setFixedHeight(wanted);
    }
    void resize_ranges(){
        const auto fm=fontMetrics();const int cell=std::max(1,fm.horizontalAdvance('M')),line=fm.height()+6;
        const int columns=plan_?int(std::min<std::size_t>(plan_->symbols.size(),std::numeric_limits<int>::max())):0;
        const int rows=plan_?int(std::min<std::size_t>(plan_->alignment.size()+1,std::numeric_limits<int>::max())):0;
        const int page=std::max(1,(viewport()->width()-nameWidth_)/cell),height=std::max(1,viewport()->height()/line-1);
        horizontalScrollBar()->setRange(0,std::max(0,columns-page));horizontalScrollBar()->setPageStep(page);
        verticalScrollBar()->setRange(0,std::max(0,rows-height));verticalScrollBar()->setPageStep(height);
    }
    const MergeContig* plan_=nullptr;const Document* source_=nullptr;
};
class MergeDialog final:public QDialog {
public:
    MergeDialog(std::shared_ptr<Document> source,std::vector<SequenceId> selected,MergeMode mode,QWidget* parent)
        :QDialog(parent),source_(std::move(source)),selected_(std::move(selected)),mode_(mode){
        setObjectName("mergeDialog");setWindowTitle(mode==MergeMode::Aligned?"Merge aligned sequences":"Find overlap and merge");resize(940,800);
        auto* outer=new QVBoxLayout(this);auto* scroll=new QScrollArea(this);scroll->setWidgetResizable(true);auto* body=new QWidget(scroll);scroll->setWidget(body);outer->addWidget(scroll,1);
        auto* layout=new QVBoxLayout(body);auto* form=new QFormLayout;form->setRowWrapPolicy(QFormLayout::WrapLongRows);form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);layout->addLayout(form);
        std::string defaultName;anyTraces_=false;
        for(const auto& row:source_->rows())if(std::find(selected_.begin(),selected_.end(),row.id)!=selected_.end()){
            if(defaultName.empty())defaultName=row.name+"_merged";
            anyTraces_=anyTraces_||((row.trace||!row.traceSpans.empty())&&row.kind==RowKind::Nucleotide);
        }
        name_=new QLineEdit(text(defaultName),this);name_->setObjectName("mergeName");name_->setToolTip("Name for the merged sequence appended by Apply.");name_->setMaxLength(65535);form->addRow("Result name",name_);
        minimum_=new QSpinBox(this);minimum_->setObjectName("mergeMinimumOverlap");minimum_->setToolTip("Minimum informative matching positions required in an overlap.");minimum_->setRange(1,100000000);minimum_->setValue(20);minimum_->setVisible(mode==MergeMode::ExactOverlap);
        edits_=new QSpinBox(this);edits_->setObjectName("mergeMaximumEdits");edits_->setRange(0,100);edits_->setVisible(mode==MergeMode::ExactOverlap);edits_->setToolTip("Maximum substitutions and internal indel bases per overlap; 0 requires an exact match.");
        if(mode==MergeMode::ExactOverlap){auto* limits=new QHBoxLayout;limits->addWidget(new QLabel("Minimum matching positions"));limits->addWidget(minimum_);limits->addSpacing(12);limits->addWidget(new QLabel("Maximum differences per overlap"));limits->addWidget(edits_);limits->addStretch();form->addRow(limits);}
        quality_=new QCheckBox("Resolve residue conflicts using original trace quality",this);quality_->setObjectName("mergeQuality");quality_->setVisible(true);quality_->setToolTip("Use original trace quality to resolve placed conflicts; missing or edited calls keep the consensus.");
        margin_=new QSpinBox(this);margin_->setObjectName("mergeQualityMargin");margin_->setToolTip("Required Q advantage over every different original call.");margin_->setRange(0,255);margin_->setValue(10);margin_->setSuffix(" Q");margin_->setVisible(true);
        auto* qualityRow=new QHBoxLayout;qualityRow->addWidget(quality_);qualityRow->addWidget(new QLabel("Required Q advantage"));qualityRow->addWidget(margin_);qualityRow->addStretch();form->addRow(qualityRow);
        contigs_=new QComboBox(this);contigs_->setObjectName("mergeContigChoice");contigs_->setToolTip("Choose the contig to append or save.");form->addRow("Result contig",contigs_);
        notice_=new QFrame(this);notice_->setObjectName("mergeNotice");auto* noticeLayout=new QVBoxLayout(notice_);noticeLayout->setContentsMargins(8,6,8,6);noticeLayout->setSpacing(3);heading_=new QLabel(this);heading_->setObjectName("mergeHeading");heading_->setWordWrap(true);auto font=heading_->font();font.setBold(true);font.setPointSize(font.pointSize()+1);heading_->setFont(font);heading_->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Minimum);noticeLayout->addWidget(heading_);
        status_=new QLabel(this);status_->setObjectName("mergeStatus");status_->setWordWrap(true);status_->setTextFormat(Qt::PlainText);status_->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Minimum);notice_->setSizePolicy(QSizePolicy::Preferred,QSizePolicy::Minimum);noticeLayout->addWidget(status_);layout->addWidget(notice_);
        auto* detailsToggle=new QToolButton(this);detailsToggle->setObjectName("mergeRulesToggle");detailsToggle->setText("Merging rules and quality policy");detailsToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);detailsToggle->setArrowType(Qt::RightArrow);detailsToggle->setCheckable(true);layout->addWidget(detailsToggle,0,Qt::AlignLeft);
        auto* details=new QLabel(mode==MergeMode::Aligned?
            "Uses the current alignment columns. Terminal regions containing only N, ? and gaps supply no evidence. Conflicting residues give an IUPAC union; internal gap conflicts retain the residue. Q resolution requires original quality for every informative call at a conflict, a concrete highest-Q call and the chosen advantage over different calls. Missing Q, ties, edited/inserted calls or indels retain the ordinary consensus.":
            "Uses the current orientation after removing alignment gaps. N/? keep their positions but supply no matching evidence. Zero differences means exact overlap; otherwise each substitution or internal inserted/deleted base costs one. Terminal overhangs are free. The minimum counts informative matching positions. Ambiguity codes other than N/? are compared literally: R versus A costs one search difference but produces no consensus conflict. Counts describe different things: search events are summed across read additions; conflict positions are unique final columns with incompatible evidence. Each added read must meet these limits against the current contig consensus. Among overlaps meeting the minimum, fewer differences win; matching support breaks ties. Equally strong repeat placements are deferred. Components are searched separately; choose one result. Excluded reads remain unchanged. Q resolves consensus conflicts only after placement; it does not change overlap acceptance.",this);
        details->setWordWrap(true);details->setVisible(false);layout->addWidget(details);connect(detailsToggle,&QToolButton::toggled,this,[details,detailsToggle](bool on){details->setVisible(on);detailsToggle->setArrowType(on?Qt::DownArrow:Qt::RightArrow);});
        auto* policy=new QLabel(source_->partitions().empty()?"Merge appends a new sequence. Original reads are retained.":"Merge uses all partitions and appends a new sequence. Original reads are retained.",this);policy->setWordWrap(true);layout->addWidget(policy);
        auto* legendRow=new QHBoxLayout;auto* legend=new QLabel("Consensus conflicts: red · Q-resolved conflicts: yellow. Drag the divider to resize sequence names.",this);legend->setWordWrap(true);legendRow->addWidget(legend,1);
        layout->addLayout(legendRow);
        alignment_=new MergeAlignmentPreview(this);layout->addWidget(alignment_);
        copyAlignment_=new QPushButton("Copy reads-to-contig alignment as FASTA",this);copyAlignment_->setObjectName("mergeCopyAlignment");layout->addWidget(copyAlignment_);
        connect(copyAlignment_,&QPushButton::clicked,this,[this]{
            if(running_||!plan_)return;
            if(plan_->revision!=source_->state_id()){invalidate();notice("error","Merge preview expired","The alignment changed. Preview again before copying.");return;}
            auto consensus=plan_->symbols;std::replace(consensus.begin(),consensus.end(),'~','-');
            QString fasta=">"+name_->text().trimmed()+"\n"+text(consensus)+"\n";
            for(const auto& row:plan_->alignment){auto aligned=row.symbols;aligned.resize(plan_->symbols.size(),'~');
                std::replace(aligned.begin(),aligned.end(),'~','-');
                fasta+=">"+text(source_->sequence(row.id).name)+"\n"+text(aligned)+"\n";}
            QApplication::clipboard()->setText(fasta);
        });
        placements_=new QTableWidget(this);placements_->setObjectName("mergePlacements");placements_->setMaximumHeight(190);placements_->setColumnCount(4);placements_->setHorizontalHeaderLabels({"Source sequence","Result / exclusion reason","Start","End"});placements_->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Interactive);placements_->setColumnWidth(0,240);placements_->horizontalHeader()->setSectionResizeMode(1,QHeaderView::Stretch);placements_->setColumnWidth(2,70);placements_->setColumnWidth(3,70);placements_->setEditTriggers(QAbstractItemView::NoEditTriggers);placements_->setAlternatingRowColors(true);layout->addWidget(placements_,1);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Apply|QDialogButtonBox::Cancel,this);outer->addWidget(buttons);
        apply_=buttons->button(QDialogButtonBox::Apply);apply_->setObjectName("mergeApply");apply_->setToolTip("Append the reviewed merged sequence to the alignment.");preview_=buttons->addButton("Preview",QDialogButtonBox::ActionRole);preview_->setObjectName("mergePreview");save_=buttons->addButton("Save FASTA…",QDialogButtonBox::ActionRole);save_->setObjectName("mergeSaveFasta");cancel_=buttons->button(QDialogButtonBox::Cancel);
        connect(buttons,&QDialogButtonBox::rejected,this,&MergeDialog::reject);connect(preview_,&QPushButton::clicked,this,[this]{preview();});connect(apply_,&QPushButton::clicked,this,[this]{apply();});connect(save_,&QPushButton::clicked,this,[this]{save_fasta();});
        connect(quality_,&QCheckBox::toggled,this,[this]{invalidate();});connect(minimum_,&QSpinBox::valueChanged,this,[this]{invalidate();});connect(margin_,&QSpinBox::valueChanged,this,[this]{invalidate();});connect(edits_,&QSpinBox::valueChanged,this,[this]{invalidate();});
        connect(name_,&QLineEdit::textChanged,this,[this]{controls();});connect(name_,&QLineEdit::textEdited,this,[this]{nameEdited_=true;});
        connect(contigs_,&QComboBox::currentIndexChanged,this,[this](int index){if(index<0||!plan_||plan_->contigs.empty())return;choose_merge_contig(*plan_,static_cast<std::size_t>(index));render();});
        invalidate();QTimer::singleShot(0,this,[this]{preview();});
        if(auto* screen=this->screen()){const auto size=screen->availableGeometry().size();resize(std::min(940,std::max(360,size.width()-40)),std::min(850,std::max(360,size.height()-60)));}
    }
    std::optional<SequenceId> appended;
protected:
    void resizeEvent(QResizeEvent* event)override{QDialog::resizeEvent(event);QTimer::singleShot(0,this,[this]{fit_notice();});}
    void reject()override{if(running_){closing_=true;cancelled_->store(true);cancel_->setEnabled(false);notice("working","Cancelling…","The source alignment has not been changed.");return;}QDialog::reject();}
private:
    void fit_notice(){
        const auto margins=notice_->layout()->contentsMargins();
        const int width=std::max(100,notice_->width()-margins.left()-margins.right()-8);
        const int statusHeight=std::max(status_->fontMetrics().height(),status_->heightForWidth(width));
        const int headingHeight=std::max(heading_->fontMetrics().height(),heading_->heightForWidth(width));
        status_->setMinimumHeight(statusHeight);heading_->setMinimumHeight(headingHeight);
        const int height=margins.top()+margins.bottom()+notice_->layout()->spacing()+statusHeight+headingHeight+8;
        if(notice_->minimumHeight()!=height){notice_->setFixedHeight(height);QTimer::singleShot(0,this,[this]{fit_notice();});}
    }
    void notice(const char* state,const QString& heading,const QString& message){
        heading_->setText(heading);status_->setText(message);
        const QString color=QString(state)=="error"?"#fde7e9":QString(state)=="partial"?"#fff1ce":QString(state)=="ready"?"#e1f3eb":"#e7effa";
        const QString border=QString(state)=="error"?"#b42332":QString(state)=="partial"?"#976100":QString(state)=="ready"?"#237a53":"#32669c";
        notice_->setStyleSheet(QString("QFrame#mergeNotice { background: %1; border: 2px solid %2; border-radius: 5px; } QFrame#mergeNotice QLabel { color: #17212b; background: transparent; border: none; }").arg(color,border));
        notice_->setProperty("mergeState",state);
        notice_->layout()->invalidate();notice_->layout()->activate();
        fit_notice();QTimer::singleShot(0,this,[this]{fit_notice();});
        if(layout()){layout()->invalidate();layout()->activate();}
    }
    bool usable()const{return plan_&&plan_->ids.size()>1&&!plan_->symbols.empty()&&!name_->text().trimmed().isEmpty();}
    void controls(){
        name_->setEnabled(!running_);minimum_->setEnabled(!running_);edits_->setEnabled(!running_);contigs_->setEnabled(!running_&&plan_&&plan_->contigs.size()>1);
        quality_->setEnabled(!running_&&anyTraces_);margin_->setEnabled(!running_&&quality_->isChecked());preview_->setEnabled(!running_&&selected_.size()>1);
        copyAlignment_->setEnabled(!running_&&usable());apply_->setEnabled(!running_&&usable());save_->setEnabled(!running_&&usable());
    }
    void invalidate(){alignment_->show_plan(nullptr,nullptr);plan_.reset();placements_->setRowCount(0);{QSignalBlocker guard(contigs_);contigs_->clear();}notice("working","Preview required","Preview updates automatically after changing settings.");controls();}
    void render(){
        if(!plan_)return;
        const auto& p=*plan_;alignment_->show_plan(&p,source_.get());
        if(!nameEdited_&&!p.ids.empty())name_->setText(text(source_->sequence(p.ids.front()).name+"_merged"));
        auto summary=QString("%1 of %2 selected sequences → %3 columns · %4 overlapping informative positions\n%5 conflicting positions (%6 residue, %7 indel) · %8 resolved by Q")
            .arg(p.ids.size()).arg(p.selectedIds.size()).arg(p.symbols.size()).arg(p.overlappingPositions).arg(p.conflictingPositions).arg(p.residueConflicts).arg(p.gapConflicts).arg(p.qualityResolved);
        if(mode_==MergeMode::ExactOverlap)summary+=QString("\n%1 edit events used: %2 substitutions, %3 inserted/deleted bases; %4 substitutions are compatible IUPAC symbol differences")
            .arg(p.editsUsed).arg(p.substitutionsUsed).arg(p.indelBasesUsed).arg(p.compatibleDifferencesUsed);
        if(p.ids.empty())notice("error","No contig found","No two selected reads have an unambiguous overlap within these limits. Review the per-sequence results below; lower the minimum or increase the difference allowance and Preview again.");
        else if(!p.omitted.empty())notice("partial","Partial contig — review excluded reads",summary+"\n"+QString("%1 reads excluded. Merge or Save uses this contig; excluded reads remain unchanged.").arg(p.omitted.size()));
        else notice("ready","Ready to merge",summary);
        placements_->setRowCount(static_cast<int>(p.selectedIds.size()));
        for(std::size_t i=0;i<p.selectedIds.size();++i){const auto id=p.selectedIds[i];const auto row=static_cast<int>(i);placements_->setItem(row,0,new QTableWidgetItem(text(source_->sequence(id).name)));
            const auto found=std::find_if(p.placements.begin(),p.placements.end(),[id](const auto& place){return place.id==id;});
            QString status="Merged",start="—",end="—";
            if(found!=p.placements.end()){start=QString::number(found->start+1);end=QString::number(found->start+found->length);}else{const auto omitted=std::find_if(p.omitted.begin(),p.omitted.end(),[id](const auto& item){return item.id==id;});status=omitted!=p.omitted.end()?"Excluded: "+text(omitted->reason):"Excluded";}
            placements_->setItem(row,1,new QTableWidgetItem(status));placements_->item(row,1)->setToolTip(status);placements_->setItem(row,2,new QTableWidgetItem(start));placements_->setItem(row,3,new QTableWidgetItem(end));
        }
        controls();
    }
    void preview(){
        if(running_||selected_.size()<2)return;
        invalidate();running_=true;closing_=false;cancelled_=std::make_shared<std::atomic_bool>(false);controls();notice("working","Computing merge preview…","Searching selected reads; Cancel leaves the source alignment unchanged.");
        MergeSettings settings;settings.mode=mode_;settings.minimumOverlap=static_cast<std::size_t>(minimum_->value());settings.resolveQuality=quality_->isChecked();settings.qualityMargin=static_cast<unsigned>(margin_->value());settings.maximumEdits=static_cast<unsigned>(edits_->value());
        const auto source=source_;const auto selected=selected_;const auto cancel=cancelled_;auto* watcher=new QFutureWatcher<Preview>(this);
        connect(watcher,&QFutureWatcher<Preview>::finished,this,[this,watcher]{auto result=watcher->result();watcher->deleteLater();running_=false;if(closing_){QDialog::reject();return;}if(!result.error.isEmpty()){notice("error","Merge preview failed",result.error);controls();return;}
            plan_=std::move(result.plan);{QSignalBlocker guard(contigs_);for(std::size_t c=0;c<plan_->contigs.size();++c){const auto& contig=plan_->contigs[c];contigs_->addItem(QString("Contig %1 — %2 sequences, %3 columns").arg(c+1).arg(contig.ids.size()).arg(contig.symbols.size()));}if(plan_->contigs.empty())contigs_->addItem(mode_==MergeMode::Aligned?"Current alignment":"No contig");contigs_->setCurrentIndex(0);}render();});
        watcher->setFuture(QtConcurrent::run([source,selected,settings,cancel]{Preview result;try{result.plan=plan_sequence_merge(*source,selected,settings,[cancel]{return cancel->load();});}catch(const std::exception& e){result.error=QString::fromUtf8(e.what());}return result;}));
    }
    void save_fasta(){
        if(running_||!usable())return;
        if(plan_->revision!=source_->state_id()){invalidate();notice("error","Merge preview expired","The alignment changed. Preview again before saving.");return;}
        const auto path=choose_export_path(this,"Save merged sequence",{},"FASTA (*.fasta *.fas *.fa);;All files (*)",OutputFormat::Fasta,source_.get());if(path.isEmpty())return;
        const auto bytes=(">"+name_->text().trimmed()+"\n"+text(plan_->symbols)+"\n").toUtf8();
        const auto error=write_export_atomic(path,OutputFormat::Fasta,source_.get(),[&](auto& out){out.write(bytes.constData(),bytes.size());});
        if(!error.isEmpty()){notice("error","Save merged sequence failed",error);return;}
        render();status_->setText(status_->text()+"\nSaved FASTA: "+path);
    }
    void apply(){if(running_||!usable())return;try{appended=apply_sequence_merge(*source_,*plan_,name_->text().trimmed().toUtf8().toStdString());accept();}catch(const std::exception& e){invalidate();notice("error","Merge preview failed",QString::fromUtf8(e.what()));}}
    std::shared_ptr<Document> source_;std::vector<SequenceId> selected_;MergeMode mode_;std::optional<MergePlan> plan_;
    bool anyTraces_=false,running_=false,closing_=false,nameEdited_=false;std::shared_ptr<std::atomic_bool> cancelled_;
    QLineEdit* name_;QSpinBox *minimum_,*margin_,*edits_;QCheckBox *quality_;QComboBox* contigs_;QFrame* notice_;QLabel *heading_,*status_;
    MergeAlignmentPreview* alignment_;QTableWidget* placements_;QPushButton *copyAlignment_,*apply_,*preview_,*cancel_,*save_;
};
}
std::optional<SequenceId> merge_sequences_dialog(std::shared_ptr<Document> source,const std::vector<SequenceId>& selected,MergeMode mode,QWidget* parent){MergeDialog dialog(std::move(source),selected,mode,parent);dialog.exec();return dialog.appended;}
void MainWindow::merge_sequences(bool findOverlap){
    if (findOverlap&&!document_->partitions().empty()) return;
    if(busy_)return;
    const auto selected=view_->selected_ids();if(selected.size()<2)return;set_busy(true,"Preparing merge…");
    const auto id=merge_sequences_dialog(document_,selected,findOverlap?MergeMode::ExactOverlap:MergeMode::Aligned,this);
    if(id){view_->refresh();view_->select_ids({*id});view_->navigate_to_cell(*id,0);}set_busy(false);update_state();
}
}
