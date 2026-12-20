#include "gui/file_output.hpp"
#include "gui/sequence_clipboard.hpp"
#include <QStyledItemDelegate>
#include <map>
#include "gui/merge_dialog.hpp"
#include "gui/merge_traces.hpp"
#include "gui/table_export.hpp"
#include <QMessageBox>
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

class ConflictModel final : public QAbstractTableModel {
public:
    using QAbstractTableModel::QAbstractTableModel;
    void reset(MergePlan* plan) {
        beginResetModel();
        plan_=plan;
        if(!plan) choices_.clear();
        else for(const auto& [key,symbol]:choices_)
            if(key.first==plan->chosenContig) plan->symbols[key.second]=symbol.second;
        endResetModel();
    }
    int rowCount(const QModelIndex& = {}) const override { return plan_?int(plan_->conflicts.size()):0; }
    int columnCount(const QModelIndex& = {}) const override { return 5; }
    QVariant headerData(int section,Qt::Orientation orientation,int role) const override {
        if(role!=Qt::DisplayRole||orientation!=Qt::Horizontal)return {};
        return QStringList{"Partition","Column","Consensus","State counts","Suggestion based on"}.value(section);
    }
    Qt::ItemFlags flags(const QModelIndex& index) const override {
        auto result=QAbstractTableModel::flags(index);
        if(index.column()==2) result|=Qt::ItemIsEditable;
        return result;
    }
    QVariant data(const QModelIndex& index,int role) const override {
        if(!index.isValid()||!plan_)return {};
        const auto& conflict=plan_->conflicts[index.row()];
        const auto col=conflict.column;
        if(role==Qt::UserRole && index.column()==2) {
            const auto found=choices_.find({plan_->chosenContig,col});
            const char original=found==choices_.end()?plan_->symbols[col]:found->second.first;
            QStringList options{QString(QChar::fromLatin1(original))};
            for(const auto& [base,count]:counts(col))options.append(QString(base));
            if(conflict.resolvedByQuality)options.append(QString(QChar::fromLatin1(conflict.symbolConsensus)));
            options.append("N");
            options.removeDuplicates();
            return options;
        }
        if(role==Qt::EditRole && index.column()==2)return QString(QChar::fromLatin1(plan_->symbols[col]));
        if(role!=Qt::DisplayRole)return {};
        switch(index.column()) {
        case 0: {
            std::size_t end=0;
            for(const auto& part:plan_->source->partitions()) {
                end+=part.width;
                if(col<end)return text(part.name);
            }
            return "—";
        }
        case 1:return QVariant::fromValue<qulonglong>(col+1);
        case 2:return QString(QChar::fromLatin1(plan_->symbols[col]));
        case 3: {
            QStringList values;
            for(const auto& [base,count]:counts(col))
                values.append(QString("%1 × %2").arg(base).arg(count));
            return values.join("   ");
        }
        default:return conflict.resolvedByQuality?"Trace quality":"Symbols";
        }
    }
    bool setData(const QModelIndex& index,const QVariant& value,int role) override {
        if(role!=Qt::EditRole || !data(index,Qt::UserRole).toStringList().contains(value.toString()))return false;
        const auto col=plan_->conflicts[index.row()].column;
        auto& current=plan_->symbols[col];
        auto& choice=choices_[{plan_->chosenContig,col}];
        if(!choice.first)choice.first=current;
        current=choice.second=value.toString().front().toLatin1();
        emit dataChanged(index,index);
        return true;
    }
private:
    std::map<QChar,int> counts(std::size_t col) const {
        std::map<QChar,int> result;
        for(const auto& row:plan_->alignment) {
            if(col>=row.symbols.size())continue;
            if(plan_->settings.mode==MergeMode::ExactOverlap && (col<row.begin || col>=row.end))continue;
            const auto symbol=row.symbols[col];
            ++result[is_gap(symbol)?QChar('-'):QChar::fromLatin1(symbol).toUpper()];
        }
        return result;
    }
    MergePlan* plan_=nullptr;
    // Keep the original suggestion available across saves and contig switches.
    std::map<std::pair<std::size_t,std::size_t>,std::pair<char,char>> choices_;
};

class ConsensusDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void initStyleOption(QStyleOptionViewItem* option,const QModelIndex& index) const override {
        QStyledItemDelegate::initStyleOption(option,index);
        option->text+="  ▾";
    }
    QWidget* createEditor(QWidget* parent,const QStyleOptionViewItem&,const QModelIndex& index) const override {
        auto* box=new QComboBox(parent);
        for(const auto& option:index.data(Qt::UserRole).toStringList()) {
            const auto label=option=="-"?QString("Gap"):option;
            box->addItem(box->count()?label:label+" (suggested)",option);
        }
        auto* self=const_cast<ConsensusDelegate*>(this);
        connect(box,&QComboBox::activated,self,[self,box]{
            emit self->commitData(box);
            emit self->closeEditor(box);
        });
        return box;
    }
    void setEditorData(QWidget* widget,const QModelIndex& index) const override {
        auto* box=static_cast<QComboBox*>(widget);
        box->setCurrentIndex(box->findData(index.data(Qt::EditRole)));
    }
    void setModelData(QWidget* widget,QAbstractItemModel* model,const QModelIndex& index) const override {
        model->setData(index,static_cast<QComboBox*>(widget)->currentData(),Qt::EditRole);
    }
};

// Paint visible cells only; long previews do not create a widget per residue.
class MergeAlignmentPreview final:public QAbstractScrollArea {
public:
    MergeAlignmentPreview(QWidget* parent):QAbstractScrollArea(parent){
        setObjectName("mergeAlignment");viewport()->setMouseTracking(true);setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));setMinimumHeight(0);
        connect(horizontalScrollBar(),&QScrollBar::valueChanged,viewport(),qOverload<>(&QWidget::update));
        connect(verticalScrollBar(),&QScrollBar::valueChanged,viewport(),qOverload<>(&QWidget::update));
    }
    int cell_width() const { return std::max(12,fontMetrics().horizontalAdvance('M')+6); }
    std::function<void(std::size_t)> clicked;
    ResiduePalette colors=ResiduePalette::Classic;
    CustomResidueColors custom=default_residue_colors();
    std::optional<std::size_t> selected;
    void reveal(std::size_t col) {
        selected=col;
        horizontalScrollBar()->setValue(int(col)-horizontalScrollBar()->pageStep()/2);
        verticalScrollBar()->setValue(0);
        viewport()->update();
    }
    void show_plan(const MergeContig* plan,const Document* source){selected.reset();plan_=plan;source_=source;resize_ranges();fit_height();updateGeometry();if(parentWidget()&&parentWidget()->layout()){parentWidget()->layout()->invalidate();parentWidget()->layout()->activate();}viewport()->update();}

protected:
    void mousePressEvent(QMouseEvent* e)override{if(e->button()==Qt::LeftButton&&std::abs(int(e->position().x())-nameWidth_)<=3){dragging_=true;e->accept();return;}
        const auto x=int(e->position().x())-nameWidth_;
        if(plan_&&x>=0&&clicked&&e->button()==Qt::LeftButton)
            clicked(horizontalScrollBar()->value()+x/cell_width());
        QAbstractScrollArea::mousePressEvent(e);
    }
    void mouseMoveEvent(QMouseEvent* e)override{if(dragging_){nameWidth_=std::clamp(int(e->position().x()),80,std::max(80,viewport()->width()-60));resize_ranges();fit_height();viewport()->update();}viewport()->setCursor(dragging_||std::abs(int(e->position().x())-nameWidth_)<=3?Qt::SplitHCursor:Qt::ArrowCursor);}
    void mouseReleaseEvent(QMouseEvent* e)override{dragging_=false;QAbstractScrollArea::mouseReleaseEvent(e);}
    void resizeEvent(QResizeEvent* e)override{QAbstractScrollArea::resizeEvent(e);resize_ranges();QTimer::singleShot(0,this,[this]{fit_height();});}
    void paintEvent(QPaintEvent*)override{
        QPainter p(viewport());const auto paper=palette().color(QPalette::Base);p.fillRect(viewport()->rect(),paper);if(!plan_||!source_)return;
        p.setFont(font());const auto fm=fontMetrics();const int cell=cell_width(),line=fm.height()+6,names=nameWidth_;
        const auto first=std::size_t(horizontalScrollBar()->value());const auto end=std::min(plan_->symbols.size(),first+std::size_t(std::max(0,viewport()->width()-names)/cell+1));
        p.setPen(palette().color(QPalette::Text));p.drawText(4,line-fm.descent(),"Result column");
        for(auto c=first;c<end;++c)if((c+1)%10==0)p.drawText(names+int(c-first)*cell,line-fm.descent(),QString::number(c+1));
        const auto firstColumnLabel=QString::number(first+1);const int labelWidth=fm.horizontalAdvance(firstColumnLabel)+12;p.fillRect(names,0,labelWidth,line,paper);p.setPen(palette().color(QPalette::Text));p.drawText(names+4,line-fm.descent(),firstColumnLabel);
        const auto top=std::size_t(verticalScrollBar()->value());const auto bottom=std::min(plan_->alignment.size()+1,top+std::size_t(std::max(0,viewport()->height()/line)));
        for(auto row=top;row<bottom;++row){
            const int y=int(row-top+1)*line;const auto label=row?text(source_->sequence(plan_->alignment[row-1].id).name):QString("Merged result");
            p.fillRect(0,y,names,line,row?paper:palette().color(QPalette::AlternateBase));
            p.setPen(palette().color(QPalette::Text));p.drawText(QRect(4,y,names-8,line),Qt::AlignVCenter,fm.elidedText(label,Qt::ElideRight,names-8));
            p.save();p.setClipRect(QRect(names,y,viewport()->width()-names,line));
            for(auto c=first;c<end;++c){
                const int x=names+int(c-first)*cell;
                const auto conflict=std::lower_bound(plan_->conflicts.begin(),plan_->conflicts.end(),c,[](const auto& item,std::size_t column){return item.column<column;});
                const bool marked=conflict!=plan_->conflicts.end() && conflict->column==c;
                auto background=paper;
                if(marked) {
                    background=conflict->resolvedByQuality?QColor("#fff0a6"):QColor("#ffd7dc");
                    if(selected==c)background=QColor("#c1e6ff");
                    p.fillRect(x,y,cell,line,background);
                }
                char symbol=plan_->symbols[c];
                if(row){const auto& read=plan_->alignment[row-1];symbol=c>=read.begin&&c<read.end?read.symbols[c]:' ';}
                const auto ink=alignment_residue_paint(symbol,colors,ResidueDisplay::Letters,custom,background).foreground;
                p.setPen(marked?on_light(ink,background):ink);
                p.drawText(QRect(x,y,cell,line),Qt::AlignCenter,QString(QChar::fromLatin1(symbol)));
            }p.restore();
        }
        std::size_t border=0;
        p.setPen(QPen(paper.lightness()<128?QColor("#73e4ff"):QColor("#215080"),2));
        for(const auto& part:source_->partitions()){
            border+=part.width;
            if(border<first||border>=end)continue;
            const int x=names+int(border-first)*cell;
            p.drawLine(x,0,x,viewport()->height());
        }
        if(selected && *selected>=first && *selected<end) {
            const int x=names+int(*selected-first)*cell;
            const int height=std::min(viewport()->height()-line,int(bottom-top)*line);
            p.setPen(QPen(QColor("#005392"),2));
            p.drawRect(x+1,line+1,cell-2,height-2);
            p.setPen(Qt::NoPen);
            p.setBrush(paper.lightness()<128?QColor("#77d7ff"):QColor("#005392"));
            p.drawPolygon(QPolygon{{x,line-5},{x+cell,line-5},{x+cell/2,line+1}});
        }
        p.setPen(QPen(QColor("#657589"),2));
        p.drawLine(names-1,0,names-1,viewport()->height());
    }
private:
    int nameWidth_=180;bool dragging_=false;
    void fit_height(){
        const auto fm=fontMetrics();const auto rows=plan_?plan_->alignment.size()+2:std::size_t(1);
        const bool horizontal=plan_&&plan_->symbols.size()>std::size_t(std::max(1,(viewport()->width()-nameWidth_)/cell_width()));
        const int wanted=int(std::min<std::size_t>(rows,6))*(fm.height()+6)+2*frameWidth()+2+(horizontal?horizontalScrollBar()->sizeHint().height():0);
        if(minimumHeight()!=wanted)setFixedHeight(wanted);
    }
    void resize_ranges(){
        const auto fm=fontMetrics();const int cell=cell_width(),line=fm.height()+6;
        const int columns=plan_?int(std::min<std::size_t>(plan_->symbols.size(),std::numeric_limits<int>::max())):0;
        const int rows=plan_?int(std::min<std::size_t>(plan_->alignment.size()+1,std::numeric_limits<int>::max())):0;
        const int page=std::max(1,(viewport()->width()-nameWidth_)/cell),height=std::max(1,viewport()->height()/line-1);
        horizontalScrollBar()->setRange(0,std::max(0,columns-page));horizontalScrollBar()->setPageStep(page);
        verticalScrollBar()->setRange(0,std::max(0,rows-height));verticalScrollBar()->setPageStep(height);
    }
    const MergeContig* plan_=nullptr;const Document* source_=nullptr;
};
// Stretch a single column without sacrificing its header on narrow screens.
// Other columns stay interactive even while the viewport changes size.
class TableFit final : public QObject {
public:
    TableFit(QTableView* table,int flexible,bool fitRows):QObject(table),table_(table),
        flexible_(flexible),fitRows_(fitRows) {
        table_->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        auto* header=table_->horizontalHeader();
        header->setSectionResizeMode(QHeaderView::Interactive);
        header->setSectionResizeMode(flexible,QHeaderView::Fixed);
        table_->viewport()->installEventFilter(this);
        // Fitting the table can change its viewport and scrollbar ranges.
        // Handle those signals after Qt finishes the current geometry update.
        refit_.setSingleShot(true);
        connect(&refit_,&QTimer::timeout,this,[this]{fit();});
        connect(header,&QHeaderView::sectionResized,this,[this](int column,int,int){
            if(column!=flexible_)refit_.start();
        });
        if(fitRows_) {
            connect(table_->horizontalScrollBar(),&QScrollBar::rangeChanged,this,[this]{refit_.start();});
            connect(table_->model(),&QAbstractItemModel::rowsRemoved,this,[this]{refit_.start();});
        }
    }
    void initialize() {
        auto* header=table_->horizontalHeader();
        for(int i=0;i<header->count();++i) {
            if(i==flexible_)continue;
            if(fitRows_)table_->resizeColumnToContents(i);
            else table_->setColumnWidth(i,header->sectionSizeHint(i)+6);
        }
        fit();
    }
protected:
    bool eventFilter(QObject*,QEvent* event) override {
        if(event->type()==QEvent::Resize)refit_.start();
        return false;
    }
private:
    void fit() {
        auto* header=table_->horizontalHeader();
        const int viewportWidth=table_->viewport()->width();
        const int otherColumns=header->length()-table_->columnWidth(flexible_);
        const int width=std::max(header->sectionSizeHint(flexible_)+6,viewportWidth-otherColumns);
        table_->setColumnWidth(flexible_,width);
        if(!fitRows_)return;

        int height=header->sizeHint().height()+2*table_->frameWidth();
        for(int i=0;i<std::min(5,table_->model()->rowCount());++i)height+=table_->rowHeight(i);
        const auto* horizontal=table_->horizontalScrollBar();
        if(horizontal->maximum()>0 || otherColumns+width>viewportWidth)
            height+=horizontal->sizeHint().height();
        if(table_->minimumHeight()!=height || table_->maximumHeight()!=height)
            table_->setFixedHeight(height);
    }
    QTableView* table_;
    int flexible_;
    bool fitRows_;
    QTimer refit_;
};

QPushButton* copy_button(QTableView* table,const QString& name) {
    auto* button=new QPushButton("Copy table");
    button->setObjectName(name);
    button->setToolTip("Copy all rows and column headings as tab-separated text.");
    QObject::connect(button,&QPushButton::clicked,table,[table]{
        try { QApplication::clipboard()->setText(copy_model_table(table->model())); }
        catch(const std::exception& e){QMessageBox::warning(table,"Copy table",e.what());}
    });
    return button;
}

class MergeDialog final:public QDialog {
public:
    MergeDialog(std::shared_ptr<Document> source,std::vector<SequenceId> selected,MergeMode mode,QWidget* parent)
        :QDialog(parent),source_(std::move(source)),selected_(std::move(selected)),mode_(mode){
        setObjectName("mergeDialog");setWindowTitle(mode==MergeMode::Aligned?"Merge aligned sequences":"Find overlap and merge");resize(1120,800);
        auto* outer=new QVBoxLayout(this);auto* scroll=new QScrollArea(this);scroll->setWidgetResizable(true);auto* body=new QWidget(scroll);scroll->setWidget(body);outer->addWidget(scroll,1);
        auto* layout=new QVBoxLayout(body);
        auto* top=new QHBoxLayout;
        auto* form=new QFormLayout;
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
        form->setFormAlignment(Qt::AlignTop);
        form->setVerticalSpacing(3);
        top->addLayout(form,3);
        layout->addLayout(top);
        std::string defaultName;anyTraces_=false;
        for(const auto& row:source_->rows())if(std::find(selected_.begin(),selected_.end(),row.id)!=selected_.end()){
            if(defaultName.empty())defaultName=row.name+"_merged";
            anyTraces_=anyTraces_||((row.trace||!row.traceSpans.empty())&&row.kind==RowKind::Nucleotide);
        }
        name_=new QLineEdit(text(defaultName),this);name_->setObjectName("mergeName");name_->setToolTip("Name for the merged sequence appended by Apply.");name_->setMaxLength(65535);form->addRow("Result name",name_);
        minimum_=new QSpinBox(this);minimum_->setObjectName("mergeMinimumOverlap");minimum_->setToolTip("Minimum informative matching positions required in an overlap.");minimum_->setRange(1,100000000);minimum_->setValue(20);minimum_->setVisible(mode==MergeMode::ExactOverlap);
        edits_=new QSpinBox(this);edits_->setObjectName("mergeMaximumEdits");edits_->setRange(0,100);edits_->setVisible(mode==MergeMode::ExactOverlap);edits_->setToolTip("Maximum substitutions and internal indel bases per overlap; 0 requires an exact match.");
        if(mode==MergeMode::ExactOverlap) {
            form->addRow("Minimum matching positions",minimum_);
            form->addRow("Maximum differences per overlap",edits_);
        }
        quality_=new QCheckBox("Resolve residue conflicts using original trace quality",this);quality_->setObjectName("mergeQuality");quality_->setVisible(true);quality_->setToolTip("Use original trace quality to resolve placed conflicts; missing or edited calls keep the consensus.");
        margin_=new QSpinBox(this);margin_->setObjectName("mergeQualityMargin");margin_->setToolTip("Required Q advantage over every different original call.");margin_->setRange(0,255);margin_->setValue(10);margin_->setSuffix(" Q");margin_->setVisible(true);
        if(mode==MergeMode::ExactOverlap) {
            form->addRow(quality_);
            form->addRow("Required Q advantage",margin_);
        } else {
            auto* qualityRow=new QHBoxLayout;
            qualityRow->addWidget(quality_);
            qualityRow->addWidget(new QLabel("Required Q advantage"));
            qualityRow->addWidget(margin_);
            qualityRow->addStretch();
            form->addRow(qualityRow);
        }
        contigs_=new QComboBox(this);
        contigs_->setObjectName("mergeContigChoice");
        contigs_->setToolTip("Choose the contig to append or save.");
        if(mode==MergeMode::ExactOverlap) {
            auto* label=new QLabel("Result contig");
            auto emphasis=label->font();
            emphasis.setBold(true);
            label->setFont(emphasis);
            contigs_->setFont(emphasis);
            contigs_->setMinimumHeight(contigs_->sizeHint().height()+6);
            contigs_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
            contigs_->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
            label->setBuddy(contigs_);
            form->addRow(label,contigs_);
        } else contigs_->hide();

        notice_=new QFrame(this);
        notice_->setObjectName("mergeNotice");
        auto* noticeLayout=new QVBoxLayout(notice_);
        noticeLayout->setContentsMargins(7,3,7,3);
        noticeLayout->setSpacing(1);
        heading_=new QLabel(this);
        heading_->setObjectName("mergeHeading");
        heading_->setWordWrap(true);
        auto font=heading_->font();
        font.setBold(true);
        heading_->setFont(font);
        noticeLayout->addWidget(heading_);
        status_=new QLabel(this);
        status_->setObjectName("mergeStatus");
        status_->setWordWrap(true);
        status_->setTextFormat(Qt::PlainText);
        noticeLayout->addWidget(status_);
        if(mode==MergeMode::ExactOverlap)top->addWidget(notice_,2,Qt::AlignTop);
        else layout->addWidget(notice_);
        auto* detailsToggle=new QToolButton(this);detailsToggle->setObjectName("mergeRulesToggle");detailsToggle->setText("Merging rules and quality policy");detailsToggle->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);detailsToggle->setArrowType(Qt::RightArrow);detailsToggle->setCheckable(true);layout->addWidget(detailsToggle,0,Qt::AlignLeft);
        auto* details=new QLabel(mode==MergeMode::Aligned?
            "Uses the current alignment columns. Terminal regions containing only N, ? and gaps supply no evidence. Conflicting residues give an IUPAC union; internal gap conflicts retain the residue. Q resolution requires original quality for every informative call at a conflict, a concrete highest-Q call and the chosen advantage over different calls. Missing Q, ties, edited/inserted calls or indels retain the ordinary consensus.":
            "Uses the current orientation after removing alignment gaps. N/? keep their positions but supply no matching evidence. Zero differences means exact overlap; otherwise each substitution or internal inserted/deleted base costs one. Terminal overhangs are free. The minimum counts informative matching positions. Ambiguity codes other than N/? are compared literally: R versus A costs one search difference but produces no consensus conflict. Counts describe different things: search events are summed across read additions; conflict positions are unique final columns with incompatible evidence. Each added read must meet these limits against the current contig consensus. Among overlaps meeting the minimum, fewer differences win; matching support breaks ties. Equally strong repeat placements are deferred. Components are searched separately; choose one result. Excluded reads remain unchanged. Q resolves consensus conflicts only after placement; it does not change overlap acceptance.",this);
        details->setWordWrap(true);details->setVisible(false);layout->addWidget(details);connect(detailsToggle,&QToolButton::toggled,this,[details,detailsToggle](bool on){details->setVisible(on);detailsToggle->setArrowType(on?Qt::DownArrow:Qt::RightArrow);});
        auto* policy=new QLabel("Merge appends a new sequence at the bottom of the alignment. Original reads are retained.",this);
        policy->setWordWrap(true);
        auto* legend=new QLabel("Red marks conflicts, yellow marks quality-based calls and blue marks the selected column. Click a consensus letter below to change it.",this);
        legend->setWordWrap(true);
        layout->addWidget(legend);
        alignment_=new MergeAlignmentPreview(this);layout->addWidget(alignment_);
        if(auto* window=dynamic_cast<QMainWindow*>(parent)) {
            if(auto* view=dynamic_cast<AlignmentView*>(window->centralWidget())){
                auto previewFont=view->font();
                if(previewFont.pointSize()>0)previewFont.setPointSize(std::max(11,previewFont.pointSize()));
                alignment_->setFont(previewFont);
                alignment_->colors=view->residue_palette();
                alignment_->custom=view->custom_residue_colors();
            }
        }
        copyAlignment_=new QPushButton("Copy reads-to-contig alignment as FASTA",this);copyAlignment_->setObjectName("mergeCopyAlignment");layout->addWidget(copyAlignment_);
        connect(copyAlignment_,&QPushButton::clicked,this,[this]{
            if(running_||!plan_)return;
            if(plan_->revision!=source_->state_id()){invalidate();notice("error","Merge preview expired","The alignment changed. Preview again before copying.");return;}
            auto consensus=plan_->symbols;std::replace(consensus.begin(),consensus.end(),'~','-');
            QString fasta=">"+name_->text().trimmed()+"\n"+text(consensus)+"\n";
            for(const auto& row:plan_->alignment){auto aligned=row.symbols;aligned.resize(plan_->symbols.size(),'~');
                std::replace(aligned.begin(),aligned.end(),'~','-');
                fasta+=">"+text(source_->sequence(row.id).name)+"\n"+text(aligned)+"\n";}
            if(source_->partitions().empty()){QApplication::clipboard()->setText(fasta);return;}
            try {
                std::vector<Record> rows{{name_->text().trimmed().toStdString(),plan_->symbols,RowKind::Nucleotide}};
                for(const auto& read:plan_->alignment)
                    rows.push_back({source_->sequence(read.id).name,read.symbols,RowKind::Nucleotide});
                Document copy;
                copy.load(std::move(rows));
                copy.restore_partitions(source_->partitions());
                copy_sequence_alignment(copy,fasta);
            } catch(const std::exception& e){notice("error","Copy failed",QString::fromUtf8(e.what()));}
        });
        placements_=new QTableWidget(this);
        placements_->setObjectName("mergePlacements");
        placements_->setColumnCount(4);
        placements_->setHorizontalHeaderLabels({"Source sequence","Result / exclusion reason","Start","End"});
        placements_->setEditTriggers(QAbstractItemView::NoEditTriggers);
        placements_->setAlternatingRowColors(true);
        placements_->horizontalHeader()->setResizeContentsPrecision(-1);
        placements_->setVisible(mode==MergeMode::ExactOverlap);
        placementFit_=new TableFit(placements_,0,true);
        if(mode==MergeMode::ExactOverlap) {
            layout->addWidget(placements_);
            layout->addWidget(copy_button(placements_,"mergeCopyPlacements"),0,Qt::AlignLeft);
        }
        conflicts_=new QTableView(this);
        conflicts_->setObjectName("mergeConflicts");
        conflicts_->setMinimumHeight(124);
        model_=new ConflictModel(conflicts_);
        conflicts_->setModel(model_);
        conflicts_->setItemDelegateForColumn(2,new ConsensusDelegate(conflicts_));
        conflicts_->setEditTriggers(QAbstractItemView::DoubleClicked|QAbstractItemView::EditKeyPressed);
        conflicts_->setSelectionMode(QAbstractItemView::SingleSelection);
        conflicts_->setSelectionBehavior(QAbstractItemView::SelectRows);
        auto* conflictFit=new TableFit(conflicts_,3,false);
        conflictFit->initialize();
        conflicts_->setToolTip("Click a consensus letter to choose another symbol. Click any conflict to see it in the alignment.");
        auto* review=new QHBoxLayout;
        review->addWidget(conflicts_,3);
        traces_=new MergeTraces(this);
        traces_->hide();
        review->addWidget(traces_,1);
        layout->addLayout(review,1);
        layout->addWidget(copy_button(conflicts_,"mergeCopyConflicts"),0,Qt::AlignLeft);
        connect(conflicts_,&QTableView::clicked,this,[this](const QModelIndex& index){
            if(index.column()==2) {
                conflicts_->edit(index);
                if(auto* box=conflicts_->findChild<QComboBox*>())box->showPopup();
            }
        });
        connect(model_,&ConflictModel::dataChanged,this,[this]{alignment_->viewport()->update();});
        connect(conflicts_->selectionModel(),&QItemSelectionModel::currentRowChanged,this,[this](const QModelIndex& index){
            if(!plan_)return;
            std::optional<std::size_t> column;
            if(index.isValid()) {
                column=plan_->conflicts[index.row()].column;
                alignment_->reveal(*column);
            }
            traces_->show_column(*plan_,column,alignment_->colors,alignment_->custom);
        });
        alignment_->clicked=[this](std::size_t col){
            if(!plan_||col>=plan_->symbols.size())return;
            const auto& items=plan_->conflicts;
            const auto hit=std::lower_bound(items.begin(),items.end(),col,[](const auto& item,auto pos){return item.column<pos;});
            if(hit==items.end()||hit->column!=col){
                conflicts_->selectionModel()->clear();
                alignment_->selected.reset();
                alignment_->viewport()->update();
                return;
            }
            const auto index=model_->index(int(hit-items.begin()),0);
            conflicts_->setCurrentIndex(index);
            conflicts_->scrollTo(index);
        };
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Apply|QDialogButtonBox::Cancel,this);
        auto* footer=new QHBoxLayout;
        footer->addWidget(policy,1);
        footer->addWidget(buttons);
        outer->addLayout(footer);
        apply_=buttons->button(QDialogButtonBox::Apply);apply_->setObjectName("mergeApply");apply_->setToolTip("Append the reviewed merged sequence to the alignment.");preview_=buttons->addButton("Preview",QDialogButtonBox::ActionRole);preview_->setObjectName("mergePreview");save_=buttons->addButton("Save FASTA…",QDialogButtonBox::ActionRole);save_->setObjectName("mergeSaveFasta");cancel_=buttons->button(QDialogButtonBox::Cancel);
        connect(buttons,&QDialogButtonBox::rejected,this,&MergeDialog::reject);connect(preview_,&QPushButton::clicked,this,[this]{preview();});connect(apply_,&QPushButton::clicked,this,[this]{apply();});connect(save_,&QPushButton::clicked,this,[this]{save_fasta();});
        connect(quality_,&QCheckBox::toggled,this,[this]{invalidate();});connect(minimum_,&QSpinBox::valueChanged,this,[this]{invalidate();});connect(margin_,&QSpinBox::valueChanged,this,[this]{invalidate();});connect(edits_,&QSpinBox::valueChanged,this,[this]{invalidate();});
        connect(name_,&QLineEdit::textChanged,this,[this]{controls();});connect(name_,&QLineEdit::textEdited,this,[this]{nameEdited_=true;});
        connect(contigs_,&QComboBox::currentIndexChanged,this,[this](int index){if(index<0||!plan_||plan_->contigs.empty())return;choose_merge_contig(*plan_,static_cast<std::size_t>(index));render();});
        invalidate();QTimer::singleShot(0,this,[this]{preview();});
        if(auto* screen=this->screen()){const auto size=screen->availableGeometry().size();resize(std::min(1120,std::max(360,size.width()-40)),std::min(850,std::max(360,size.height()-60)));}
    }
    std::optional<SequenceId> appended;
protected:
    void resizeEvent(QResizeEvent* event)override{QDialog::resizeEvent(event);QTimer::singleShot(0,this,[this]{fit_notice();});}
    void reject()override{if(running_){closing_=true;cancelled_->store(true);cancel_->setEnabled(false);notice("working","Cancelling…","The source alignment has not been changed.");return;}QDialog::reject();}
private:
    void fit_notice(){
        const auto margins=notice_->layout()->contentsMargins();
        const int width=std::max(80,notice_->contentsRect().width()-margins.left()-margins.right());
        // Measure the actual available width. Fixed label minima from an
        // earlier, narrower layout would prevent the banner shrinking.
        const int height=heading_->heightForWidth(width)+status_->heightForWidth(width)
                         +margins.top()+margins.bottom()+notice_->layout()->spacing()+2*notice_->frameWidth();
        if(notice_->height()!=height || notice_->minimumHeight()!=height)
            notice_->setFixedHeight(height);
        notice_->parentWidget()->layout()->activate();
        notice_->layout()->activate();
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
    void invalidate(){traces_->hide();model_->reset(nullptr);alignment_->show_plan(nullptr,nullptr);plan_.reset();placements_->setRowCount(0);{QSignalBlocker guard(contigs_);contigs_->clear();}notice("working","Preview required","Preview updates automatically after changing settings.");controls();}
    void render(){
        if(!plan_)return;
        model_->reset(&*plan_);
        const auto& p=*plan_;alignment_->show_plan(&p,source_.get());
        if(!p.conflicts.empty())conflicts_->setCurrentIndex(model_->index(0,0));
        else traces_->show_column(p,std::nullopt,alignment_->colors,alignment_->custom);
        if(!nameEdited_&&!p.ids.empty())name_->setText(text(source_->sequence(p.ids.front()).name+"_merged"));
        auto summary=QString("%1 of %2 reads · %3 columns · %4 overlapping informative positions\nConflicts %5 (%6 residue, %7 indel) · %8 resolved by Q")
            .arg(p.ids.size()).arg(p.selectedIds.size()).arg(p.symbols.size()).arg(p.overlappingPositions).arg(p.conflictingPositions).arg(p.residueConflicts).arg(p.gapConflicts).arg(p.qualityResolved);
        if(mode_==MergeMode::ExactOverlap)summary+=QString("\n%1 %5 · substitutions %2 (%4 compatible) · indel bases %3")
            .arg(p.editsUsed).arg(p.substitutionsUsed).arg(p.indelBasesUsed).arg(p.compatibleDifferencesUsed)
            .arg(p.editsUsed==1?"edit event":"edit events");
        if(p.ids.empty())notice("error","No contig found","No two selected reads have an unambiguous overlap within these limits. Review the per-sequence results below; lower the minimum or increase the difference allowance and Preview again.");
        else if(!p.omitted.empty())notice("partial","Partial contig — review excluded reads",summary+"\n"+QString("%1 excluded. Merge and Save use this contig only.").arg(p.omitted.size()));
        else notice("ready","Ready to merge",summary);
        if(mode_==MergeMode::Aligned){fit_notice();controls();return;}
        placements_->setRowCount(static_cast<int>(p.selectedIds.size()));
        for(std::size_t i=0;i<p.selectedIds.size();++i){const auto id=p.selectedIds[i];const auto row=static_cast<int>(i);placements_->setItem(row,0,new QTableWidgetItem(text(source_->sequence(id).name)));
            const auto found=std::find_if(p.placements.begin(),p.placements.end(),[id](const auto& place){return place.id==id;});
            QString status="Merged",start="—",end="—";
            if(found!=p.placements.end()){start=QString::number(found->start+1);end=QString::number(found->start+found->length);}else{const auto omitted=std::find_if(p.omitted.begin(),p.omitted.end(),[id](const auto& item){return item.id==id;});status=omitted!=p.omitted.end()?"Excluded: "+text(omitted->reason):"Excluded";}
            placements_->setItem(row,1,new QTableWidgetItem(status));placements_->item(row,1)->setToolTip(status);placements_->setItem(row,2,new QTableWidgetItem(start));placements_->setItem(row,3,new QTableWidgetItem(end));
        }
        placementFit_->initialize();
        fit_notice();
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
        render();status_->setText(status_->text()+"\nSaved FASTA: "+path);fit_notice();
    }
    void apply(){if(running_||!usable())return;try{appended=apply_sequence_merge(*source_,*plan_,name_->text().trimmed().toUtf8().toStdString());accept();}catch(const std::exception& e){invalidate();notice("error","Merge preview failed",QString::fromUtf8(e.what()));}}
    std::shared_ptr<Document> source_;std::vector<SequenceId> selected_;MergeMode mode_;std::optional<MergePlan> plan_;
    bool anyTraces_=false,running_=false,closing_=false,nameEdited_=false;std::shared_ptr<std::atomic_bool> cancelled_;
    QLineEdit* name_;QSpinBox *minimum_,*margin_,*edits_;QCheckBox *quality_;QComboBox* contigs_;QFrame* notice_;QLabel *heading_,*status_;
    TableFit* placementFit_;
    MergeTraces* traces_;
    ConflictModel* model_;
    QTableView* conflicts_;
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
