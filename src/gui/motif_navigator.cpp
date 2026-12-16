#include "gui/motif_navigator.hpp"
#include "gui/motif_search.hpp"
#include "gui/table_export.hpp"
#include "gui/file_output.hpp"
#include "gui/alignment_view.hpp"
#include "core/version.hpp"
#include <QApplication>
#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QHeaderView>
#include <QMainWindow>
#include <QPainter>
#include <QSettings>
#include <QStyledItemDelegate>
#include <QTableView>
#include <QCheckBox>
#include <QFutureWatcher>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QSpinBox>
#include <QPushButton>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
namespace kleiotide {
MotifNavigator::MotifNavigator(QWidget* parent):QWidget(parent){
    setObjectName("motifNavigator");auto* layout=new QVBoxLayout(this);layout->setContentsMargins(8,4,8,4);
    auto* top=new QHBoxLayout;layout->addLayout(top);top->addWidget(new QLabel("Nucleotide motif",this));
    history_=new QComboBox(this);
    history_->setObjectName("motifHistory");
    history_->setEditable(true);
    history_->setInsertPolicy(QComboBox::NoInsert);
    history_->setCompleter(nullptr);
    history_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    history_->setMinimumContentsLength(12);
    history_->addItems(QSettings(QSettings::defaultFormat(),QSettings::UserScope,"Kleiotide","Kleiotide").value("motif/recent").toStringList().mid(0,15));
    history_->setCurrentIndex(-1);
    query_=history_->lineEdit();query_->setObjectName("motifQuery");query_->setPlaceholderText("Nucleotide / IUPAC motif");query_->setClearButtonEnabled(true);top->addWidget(history_,1);
    scope_=new QCheckBox("Limit to selected sequences",this);
    scope_->setObjectName("motifScope");
    scope_->setToolTip("Search only the currently selected sequence names.");
    top->addWidget(scope_);
    find_=new QPushButton("Find",this);find_->setObjectName("motifFind");find_->setToolTip("Find the first match after a change. Click again to go to the next match.");top->addWidget(find_);
    previous_=new QPushButton("Previous",this);previous_->setObjectName("motifPrevious");previous_->setToolTip("Go back one match (Shift+F3).");top->addWidget(previous_);
    auto* options=new QHBoxLayout;layout->addLayout(options);
    ignoreGaps_=new QCheckBox("Ignore gaps",this);ignoreGaps_->setObjectName("motifIgnoreGaps");ignoreGaps_->setChecked(true);ignoreGaps_->setToolTip("Ignore open/locked gaps in the query and rows. Otherwise match aligned gap types exactly; dot means open gap.");
    reverse_=new QCheckBox("Include reverse complement",this);reverse_->setObjectName("motifReverse");
    compatible_=new QCheckBox("Compatible IUPAC",this);compatible_->setObjectName("motifCompatible");compatible_->setToolTip("Match shared possible bases. N/? can match any base; T/U are compatible. Off: literal codes, case-insensitive.");
    wrap_=new QCheckBox("Wrap around",this);wrap_->setObjectName("motifWrap");wrap_->setChecked(true);
    regex_=new QCheckBox("Regex",this);regex_->setObjectName("motifRegex");regex_->setToolTip("Perl-style regex, case-insensitive: [AG], A.{2,4}G, (AAG|CTT), ^ and $. Dot is a wildcard; use ~ for an open gap with Ignore gaps off. IUPAC expansion is disabled in regex mode. Empty matches are not selectable and are skipped.");
    excludeNOnly_=new QCheckBox("Exclude N-only matches",this);excludeNOnly_->setObjectName("motifExcludeNOnly");excludeNOnly_->setToolTip("Exclude intervals whose non-gap symbols are all N (case-insensitive). Mixed matches and gap-only matches remain. Applies to literal and regex searches on both strands.");
    for(auto* box:{ignoreGaps_,reverse_,compatible_,regex_,wrap_,excludeNOnly_})options->addWidget(box);
    auto* label=new QLabel("Mismatches allowed",this);
    mismatches_=new QSpinBox(this);
    mismatches_->setObjectName("motifMismatches");
    mismatches_->setToolTip("Maximum substitutions in a literal match. With Ignore gaps enabled, gaps count toward neither the motif length nor mismatches.");
    label->setBuddy(mismatches_);
    options->addWidget(label);
    options->addWidget(mismatches_);
    options->addStretch();
    hits_=new QPushButton("Hit list…",this);
    hits_->setObjectName("motifHitList");
    hits_->setToolTip("Inspect all matches, jump to a site or export the table.");
    options->addWidget(hits_);
    connect(hits_,&QPushButton::clicked,this,&MotifNavigator::show_hits);
    cancel_=new QPushButton("Cancel search",this);cancel_->setObjectName("motifCancel");options->addWidget(cancel_);
    find_->setFixedWidth(std::max(find_->sizeHint().width(),hits_->sizeHint().width()));
    hits_->setFixedWidth(find_->width());
    previous_->setFixedWidth(std::max(previous_->sizeHint().width(),cancel_->sizeHint().width()));
    cancel_->setFixedWidth(previous_->width());
    counts_=new QLabel("No completed search",this);counts_->setObjectName("motifCounts");counts_->setTextFormat(Qt::PlainText);counts_->setToolTip("Total counts unique aligned intervals. A both-strand interval contributes to Forward and Reverse, but only once to Total.");layout->addWidget(counts_);
    result_=new QLabel("Find selects the first match. Click Find again for the next match, or Previous to go back.",this);result_->setObjectName("motifResult");result_->setWordWrap(true);result_->setTextFormat(Qt::PlainText);layout->addWidget(result_);
    connect(find_,&QPushButton::clicked,this,[this]{next();});connect(query_,&QLineEdit::returnPressed,this,[this]{next();});
    connect(previous_,&QPushButton::clicked,this,[this]{next(true);});
    connect(cancel_,&QPushButton::clicked,this,[this]{cancel();});
    connect(query_,&QLineEdit::textChanged,this,[this]{invalidate("Search settings changed. Choose Find.");});
    connect(scope_,&QCheckBox::toggled,this,[this]{invalidate("Search scope changed. Choose Find.");});
    for(auto* box:{ignoreGaps_,reverse_,compatible_,excludeNOnly_})connect(box,&QCheckBox::toggled,this,[this]{invalidate("Search settings changed. Choose Find.");});
    connect(regex_,&QCheckBox::toggled,this,[this]{invalidate("Search syntax changed. Choose Find.");});
    connect(mismatches_,&QSpinBox::valueChanged,this,[this]{invalidate("Mismatch limit changed. Choose Find.");});
    connect(query_,&QLineEdit::textChanged,this,[this]{update_mismatch_limit();});
    connect(ignoreGaps_,&QCheckBox::toggled,this,[this]{update_mismatch_limit();});
    update_mismatch_limit();
    update_controls();
}

void MotifNavigator::remember_query(){
    const auto value=query_->text();
    QSettings settings(QSettings::defaultFormat(),QSettings::UserScope,"Kleiotide","Kleiotide");
    auto recent=settings.value("motif/recent").toStringList();
    recent.removeAll(value);
    recent.prepend(value);
    recent=recent.mid(0,15);
    settings.setValue("motif/recent",recent);
    const QSignalBlocker blockEdit(query_),blockHistory(history_);
    history_->clear();
    history_->addItems(recent);
    history_->setCurrentIndex(0);
}

namespace {
class HitModel final:public QAbstractTableModel {
public:
    const Document& doc;
    const MotifIndex& matches;
    const std::string query;
    const MotifOptions options;
    const bool regex;
    const QStringList headers{"Hit sequence","Sample","Partition","Column span","Strand","Mismatches"};
    HitModel(const Document& source,const MotifIndex& hits,const QString& motif,MotifOptions settings,bool expression)
        :doc(source),matches(hits),query(motif.toStdString()),options(settings),regex(expression){}
    int rowCount(const QModelIndex& = {}) const override {return int(std::min<std::uint64_t>(INT_MAX,matches.total));}
    int columnCount(const QModelIndex& = {}) const override {return int(headers.size());}
    QVariant headerData(int section,Qt::Orientation orientation,int role) const override {
        if(orientation==Qt::Horizontal && role==Qt::DisplayRole)return headers.value(section);
        return QAbstractTableModel::headerData(section,orientation,role);
    }
    QVariant data(const QModelIndex& item,int role) const override {
        if(!item.isValid() || (role!=Qt::DisplayRole && role!=Qt::ToolTipRole))return {};
        const auto hit=matches.at(item.row());
        const auto& row=doc.sequence(hit.id);
        const auto& m=hit.match;
        const auto span=std::string_view(row.symbols.text()).substr(m.start,m.width);
        switch(item.column()){
        case 0:return QString::fromLatin1(span.data(),qsizetype(span.size()));
        case 1:return QString::fromStdString(row.name);
        case 2:{
            if(const auto id=doc.partition_at(m.start))
                for(const auto& part:doc.partitions())if(part.id==id)return QString::fromStdString(part.name);
            return "—";
        }
        case 3:return QString("%1–%2").arg(m.start+1).arg(m.start+m.width);
        case 4:return m.bothStrands?"Both":m.reversed?"Reverse complement":"Forward";
        default:{
            if(regex)return "N/A";
            if(!options.mismatches)return "0";
            const auto count=motif_mismatches(span,query,options,m.reversed);
            if(m.bothStrands){
                const auto other=motif_mismatches(span,query,options,true);
                if(other!=count)return QString("%1 / %2").arg(count).arg(other);
            }
            return QString::number(count);
        }}
    }
};
class HitLetters final:public QStyledItemDelegate {
public:
    explicit HitLetters(QTableView* table,const AlignmentView* owner):QStyledItemDelegate(table),view(owner){}
    void paint(QPainter* painter,const QStyleOptionViewItem& option,const QModelIndex& index) const override {
        if(!view){QStyledItemDelegate::paint(painter,option,index);return;}
        painter->save();
        painter->setClipRect(option.rect);
        const auto paper=option.palette.color(QPalette::Base);
        painter->fillRect(option.rect,paper);
        int x=option.rect.x()+5;
        const auto letters=index.data().toString();
        for(const auto letter:letters){
            if(x>=option.rect.right())break;
            painter->setPen(alignment_residue_paint(letter.toLatin1(),view->residue_palette(),ResidueDisplay::Letters,
                view->custom_residue_colors(),paper).foreground);
            painter->drawText(x,option.rect.center().y()+(option.fontMetrics.ascent()-option.fontMetrics.descent())/2,QString(letter));
            x+=option.fontMetrics.horizontalAdvance(letter);
        }
        painter->restore();
    }
private:
    const AlignmentView* view;
};
}
void MotifNavigator::show_hits(){
    if(!index_||dirty_||!index_->total)return;
    const MotifOptions options{ignoreGaps_->isChecked(),reverse_->isChecked(),compatible_->isChecked(),unsigned(mismatches_->value())};
    HitModel model(*document_,*index_,query_->text(),options,regex_->isChecked());
    QDialog dialog(this);
    dialog.setWindowTitle("Motif hits");
    dialog.resize(950,370);
    auto* layout=new QVBoxLayout(&dialog);
    auto* table=new QTableView;
    table->setObjectName("motifHitTable");
    table->setModel(&model);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    auto* owner=dynamic_cast<QMainWindow*>(window());
    table->setItemDelegateForColumn(0,new HitLetters(table,owner?dynamic_cast<AlignmentView*>(owner->centralWidget()):nullptr));
    table->setColumnWidth(0,215);
    table->setColumnWidth(1,190);
    table->setColumnWidth(4,165);
    table->setColumnWidth(5,120);
    table->selectRow(int(current_));
    layout->addWidget(table);
    auto* status=new QLabel("Click a hit to select it in the alignment. Both-strand mismatch counts are forward / reverse.");
    status->setWordWrap(true);
    status->setTextFormat(Qt::PlainText);
    layout->addWidget(status);
    connect(table,&QTableView::clicked,&dialog,[this](const QModelIndex& item){
        current_=item.row();
        show_current();
    });
    const auto output=[&](bool save){
        try {
            const auto path=save?choose_table_path(&dialog,"motif-hits.xlsx",document_.get()):QString{};
            if(save && path.isEmpty())return;
            TextTable rules{{"Kleiotide version",QString::fromLatin1(version)},{"Motif",query_->text()},
                {"Scope",scope_->isChecked()?"Selected sequences":"All nucleotide sequences"},
                {"Mismatches allowed",model.regex?"N/A (regex)":QString::number(options.mismatches)},
                {"Column span","One-based, inclusive. Sequence shown in alignment orientation, including internal gaps."},
                {"Both strands","Different mismatch counts are shown as forward / reverse."}};
            for(auto* box:{ignoreGaps_,reverse_,regex_,excludeNOnly_,compatible_})
                rules.push_back({box->text(),box==compatible_&&model.regex?"N/A":box->isChecked()?"Yes":"No"});
            TextTable rows{model.headers};
            std::size_t budget=std::min<std::size_t>(document_->bulk_edit_memory_limit(),256*1024*1024);
            for(int i=0;i<model.rowCount();++i){
                QStringList fields;
                for(int c=0;c<model.columnCount();++c){
                    const auto value=model.index(i,c).data().toString();
                    const auto bytes=sizeof(QString)+2*std::size_t(value.size());
                    if(bytes>budget)throw std::length_error("Hit export exceeds the memory limit. Narrow the search.");
                    budget-=bytes;
                    fields.append(value);
                }
                rows.push_back(std::move(fields));
            }
            const TableReport report{{"Calculation methods",std::move(rules)},{"Motif hits",std::move(rows)}};
            if(!save){
                QApplication::clipboard()->setText(QString::fromUtf8(report_delimited(report)));
                status->setText("Copied the search settings and all hits.");
                return;
            }
            const auto bytes=report_bytes(path,report);
            const auto error=write_export_atomic(path,OutputFormat::Table,document_.get(),
                [&](auto& out){out.write(bytes.constData(),bytes.size());});
            status->setText(error.isEmpty()?"Saved motif hits.":error);
        } catch(const std::exception& e){status->setText(QString::fromUtf8(e.what()));}
    };
    auto* buttons=new QHBoxLayout;
    layout->addLayout(buttons);
    buttons->addStretch();
    auto* copy=new QPushButton("Copy to clipboard");
    auto* save=new QPushButton("Save as…");
    auto* close=new QPushButton("Close");
    for(auto* button:{copy,save,close})buttons->addWidget(button);
    connect(copy,&QPushButton::clicked,&dialog,[&]{output(false);});
    connect(save,&QPushButton::clicked,&dialog,[&]{output(true);});
    connect(close,&QPushButton::clicked,&dialog,&QDialog::accept);
    dialog.exec();
}
void MotifNavigator::update_mismatch_limit() {
    int length=0;
    for (const auto c:query_->text()) {
        if (c.isSpace() || (ignoreGaps_->isChecked() && (c=='.'||c=='~'||c=='-'))) continue;
        ++length;
    }
    mismatches_->setMaximum(length);
}
MotifNavigator::~MotifNavigator(){cancel();}
void MotifNavigator::cancel(){if(cancelled_)cancelled_->store(true);}
void MotifNavigator::focus_query(){query_->setFocus();query_->selectAll();}
void MotifNavigator::set_available(bool available){available_=available;update_controls();}
void MotifNavigator::update_controls(){
    const bool ready=available_&&!searching_;
    for(auto* control:std::initializer_list<QWidget*>{query_,scope_,ignoreGaps_,reverse_,compatible_,regex_,wrap_,excludeNOnly_})control->setEnabled(ready);
    compatible_->setEnabled(ready&&!regex_->isChecked());
    mismatches_->setEnabled(ready&&!regex_->isChecked());
    for(auto* button:{find_,previous_})button->setEnabled(ready&&!query_->text().trimmed().isEmpty());
    history_->setEnabled(ready);
    hits_->setEnabled(ready && !dirty_ && index_ && index_->total);
    cancel_->setEnabled(searching_);
}
void MotifNavigator::invalidate(const QString& message,bool clear){cancel();dirty_=true;
    if(clear){hit_.reset();index_.reset();counts_->setText("No completed search");if(results_changed)results_changed({});if(highlighted)highlighted({});}
    result_->setText(message+(index_?" Previous highlights remain until the next completed search or panel close.":""));update_controls();}
void MotifNavigator::close_results(){invalidate("Enter a motif and choose Find.",true);}
void MotifNavigator::set_document(std::shared_ptr<const Document> document,const std::vector<SequenceId>& selected){
    const bool changed=document_.get()!=document.get()||(document&&revision_!=document->state_id());
    const bool scopeChanged=scope_->isChecked()&&selected_!=selected;
    document_=std::move(document);revision_=document_?document_->state_id():0;selected_=selected;
    if(changed||scopeChanged)invalidate(changed?"Document changed. Choose Find to refresh the search.":"Selected sequence names changed. Choose Find.",changed);
}
void MotifNavigator::next(bool backwards){search(backwards);}
void MotifNavigator::show_current(bool wrapped){
    if(!index_||!index_->total)return;
    hit_=index_->at(current_);const auto& row=document_->sequence(hit_->id);
    auto name=QString::fromUtf8(row.name.c_str());
    if (const auto id=document_->partition_at(hit_->match.start))
        for (const auto& part : document_->partitions()) if (part.id==id)
            name+=QString(" · %1").arg(QString::fromStdString(part.name));
    result_->setText(QString("%1Match %2 of %3 · %4 · columns %5–%6 · %7").arg(wrapped?"Wrapped · ":"")
        .arg(static_cast<qulonglong>(current_+1)).arg(static_cast<qulonglong>(index_->total)).arg(name)
        .arg(static_cast<qulonglong>(hit_->match.start+1)).arg(static_cast<qulonglong>(hit_->match.start+hit_->match.width))
        .arg(hit_->match.bothStrands?"both strands":hit_->match.reversed?"reverse complement":"forward"));
    if(highlighted)highlighted(hit_);
    if(select_requested)select_requested(*hit_);
}
void MotifNavigator::search(bool backwards){
    if(!available_||searching_||!document_)return;
    const auto text=query_->text().toUtf8().toStdString();if(text.empty()){focus_query();return;}
    if(!dirty_&&index_){if(!index_->total)return;bool wrapped=false;
        if(backwards){if(current_)--current_;else if(wrap_->isChecked()){current_=index_->total-1;wrapped=true;}else{result_->setText("No previous match; wrap is off. Current match retained.");return;}}
        else{if(current_+1<index_->total)++current_;else if(wrap_->isChecked()){current_=0;wrapped=true;}else{result_->setText("No next match; wrap is off. Current match retained.");return;}}
        show_current(wrapped);return;}
    const auto snapshot=document_;const auto revision=revision_;const bool regex=regex_->isChecked(),excludeNOnly=excludeNOnly_->isChecked();
    const MotifOptions options{ignoreGaps_->isChecked(),reverse_->isChecked(),!regex&&compatible_->isChecked(),regex?0u:static_cast<unsigned>(mismatches_->value())};
    std::optional<std::vector<SequenceId>> scope;if(scope_->isChecked())scope=selected_;
    cancelled_=std::make_shared<std::atomic_bool>(false);const auto token=cancelled_;
    searching_=true;result_->setText("Searching…");update_controls();if(searching_changed)searching_changed(true);
    struct Result {MotifSearchResult search;QString error;};auto* watcher=new QFutureWatcher<Result>(this);
    connect(watcher,&QFutureWatcher<Result>::finished,this,[this,watcher,snapshot,revision,token]{
        const auto result=watcher->result();watcher->deleteLater();searching_=false;
        const bool stale=document_.get()!=snapshot.get()||!document_||document_->state_id()!=revision;
        if(searching_changed)searching_changed(false);
        if(stale)invalidate("Document changed. Search again.",true);
        else if(token->load())result_->setText(index_?"Search cancelled; the previous matches are unchanged.":"Search cancelled.");
        else if(!result.error.isEmpty())result_->setText(result.error+(index_?" Previous results are unchanged.":""));
        else{remember_query();index_=result.search.index;current_=0;dirty_=false;hit_.reset();
            counts_->setText(QString("Total: %1 · Forward: %2 · Reverse complement: %3 · Both: %4%5")
                .arg(static_cast<qulonglong>(index_->total)).arg(static_cast<qulonglong>(index_->forward)).arg(static_cast<qulonglong>(index_->reverse)).arg(static_cast<qulonglong>(index_->both))
                .arg(result.search.emptyMatches?QString(" · %1 empty regex matches ignored").arg(static_cast<qulonglong>(result.search.emptyMatches)):QString{}));
            if(results_changed)results_changed(index_);
            if(index_->total)show_current();else{if(highlighted)highlighted({});result_->setText("No matching nucleotide sequence in this scope.");}}
        update_controls();
    });
    watcher->setFuture(QtConcurrent::run([snapshot,text,options,regex,excludeNOnly,scope,token]{Result result;
        try{result.search=search_motifs(*snapshot,text,options,regex,scope,[token]{return token->load();},excludeNOnly);}
        catch(const std::exception& e){result.error=QString::fromUtf8(e.what());}return result;}));
}
}
