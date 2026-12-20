#include "gui/sequence_identifier.hpp"
#include "gui/partitions_dialog.hpp"
#include "core/session.hpp"
#include "core/translation.hpp"
#include "gui/file_output.hpp"
#include "gui/table_io.hpp"
#include "gui/table_export.hpp"

#include <QApplication>
#include <QClipboard>
#include <QStyledItemDelegate>
#include <QSortFilterProxyModel>

#include <QAbstractItemModel>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QPainter>
#include <QToolButton>
#include <QSet>
#include <QDropEvent>
#include <QFile>
#include <QFileInfo>
#include <QFormLayout>
#include <QFutureWatcher>
#include <QStyle>
#include <QTimer>
#include <QtConcurrent/QtConcurrentRun>
#include <atomic>
#include <QHeaderView>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QMimeData>
#include <QPushButton>
#include <QRegularExpression>
#include <QSpinBox>
#include <QSignalBlocker>
#include <QHash>
#include <QTableWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <limits>
#include <sstream>
#include <unordered_set>

namespace kleiotide {
namespace {
using Inputs=std::vector<ConcatenationInput>;
QString label(const std::string& text) { return QString::fromStdString(text); }

QString coordinates(std::size_t start,std::size_t width) {
    return QString("%1–%2").arg(start+1).arg(start+width);
}

void warn(QWidget* parent,const std::exception& error) {
    QMessageBox::warning(parent,"Partitions",QString::fromUtf8(error.what()));
}

QString scheme_destination(QWidget* parent,bool nexus) {
    const auto path=choose_output_filename(parent,"Save partition scheme",
        nexus?"partition.nex":"partition.txt",
        nexus?"NEXUS (*.nex *.nexus)":"Partition scheme (*.txt)");
    if (path.isEmpty()) return {};
    const auto suffix=QFileInfo(path).suffix().toLower();
    if (suffix=="kleio" || suffix=="ab1" || suffix=="abi")
        throw std::invalid_argument("Choose a text filename for the partition scheme.");
    if (QFileInfo::exists(path) && QMessageBox::question(parent,"Replace partition scheme?",
        QString("Replace the existing file %1?").arg(QFileInfo(path).fileName()))!=QMessageBox::Yes) return {};
    return path;
}

void write_scheme(const QString& path,const std::string& data) {
    const auto error=write_output_atomic(path,[&](std::ostream& out){out<<data;});
    if (!error.isEmpty()) throw std::runtime_error(error.toStdString());
}

void save_scheme(QWidget* parent,const std::string& data,bool nexus) {
    const auto path=scheme_destination(parent,nexus);
    if (!path.isEmpty()) write_scheme(path,data);
}

constexpr int inputPath=Qt::UserRole;
constexpr int leafKey=Qt::UserRole+1;
constexpr int sourceKey=Qt::UserRole+2;

class InputList final : public QListWidget {
public:
    explicit InputList(QWidget* parent) : QListWidget(parent) {
        setDragDropMode(QAbstractItemView::InternalMove);
        setDefaultDropAction(Qt::MoveAction);
        setAcceptDrops(true);
        setDropIndicatorShown(true);
        setSelectionMode(QAbstractItemView::SingleSelection);
        setToolTip("Add FASTA alignments or Kleiotide sessions. Each existing partition appears as its own row.");
    }
    std::function<void(const QStringList&)> dropped;
    std::function<void()> reordered;
protected:
    void paintEvent(QPaintEvent* event) override {
        QListWidget::paintEvent(event);
        if (count() && !draggingFiles_) return;
        QPainter painter(viewport());
        if (draggingFiles_) {
            painter.fillRect(viewport()->rect(),QColor(69,145,233,55));
            painter.setPen(QPen(QColor(47,119,193),2,Qt::DashLine));
            painter.drawRect(viewport()->rect().adjusted(1,1,-2,-2));
        }
        if (!count()) {
            painter.setPen(palette().color(QPalette::Text));
            painter.drawText(viewport()->rect(),Qt::AlignCenter,"Drop alignment files here");
        }
    }
    void dragEnterEvent(QDragEnterEvent* e) override {
        if (!local_files(e->mimeData()).isEmpty()) {
            highlight(true);e->setDropAction(Qt::CopyAction);e->accept();
        } else if (e->source()==this) QListWidget::dragEnterEvent(e);
    }
    void dragMoveEvent(QDragMoveEvent* e) override {
        if (draggingFiles_) { e->setDropAction(Qt::CopyAction);e->accept(); }
        else if (e->source()==this) QListWidget::dragMoveEvent(e);
    }
    void dragLeaveEvent(QDragLeaveEvent* event) override {
        highlight(false);QListWidget::dragLeaveEvent(event);
    }
    void dropEvent(QDropEvent* e) override {
        highlight(false);
        const auto files=local_files(e->mimeData());
        if (!files.isEmpty()) {
            if (dropped) dropped(files);
            e->setDropAction(Qt::CopyAction);e->accept();
        } else if (e->source()==this) {
            QListWidget::dropEvent(e);
            if (reordered) reordered();
        }
    }
private:
    static QStringList local_files(const QMimeData* mime) {
        QStringList files;
        for (const auto& url : mime->urls())
            if (url.isLocalFile() && QFileInfo(url.toLocalFile()).isFile()) files.append(url.toLocalFile());
        return files;
    }
    void highlight(bool active) { draggingFiles_=active;viewport()->update(); }
    bool draggingFiles_=false;
};

class CoverageDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* painter,const QStyleOptionViewItem& option,const QModelIndex& index) const override {
        const auto fraction=index.data(Qt::UserRole);
        if (!fraction.isValid() || option.state.testFlag(QStyle::State_Selected)) {
            QStyledItemDelegate::paint(painter,option,index);
            return;
        }
        auto item=option;
        initStyleOption(&item,index);
        const auto area=item.rect.adjusted(1,2,-1,-2);
        painter->save();
        painter->fillRect(item.rect,QColor("#eef0f3"));
        const int width=qRound(area.width()*fraction.toDouble());
        painter->fillRect(QRect(area.left(),area.top(),width,area.height()),QColor("#9bc9ef"));
        painter->setPen(QColor("#263749"));
        painter->drawText(item.rect.adjusted(6,0,-3,0),Qt::AlignVCenter|Qt::AlignLeft,item.text);
        painter->restore();
    }
};

// Read the full matrix directly from the preview, including for large cohorts.
class CoverageModel final : public QAbstractTableModel {
public:
    using QAbstractTableModel::QAbstractTableModel;
    void set_preview(const ConcatenationPreview* preview,QStringList headings={}) {
        beginResetModel();
        preview_=preview;
        headers_=std::move(headings);
        endResetModel();
    }
    int rowCount(const QModelIndex& = {}) const override { return preview_?int(preview_->samples.size()):0; }
    int columnCount(const QModelIndex& = {}) const override { return int(headers_.size()); }
    QVariant headerData(int section,Qt::Orientation orientation,int role) const override {
        if(orientation==Qt::Horizontal && (role==Qt::DisplayRole || role==Qt::ToolTipRole))return headers_.value(section);
        return {};
    }
    QVariant data(const QModelIndex& index,int role) const override {
        if(!index.isValid() || !preview_)return {};
        const auto& sample=preview_->samples[index.row()];
        if(index.column()==0){
            if(role==Qt::DisplayRole || role==Qt::ToolTipRole || role==Qt::UserRole+1)return label(sample.name);
            return {};
        }
        const auto part=index.column()-1;
        const auto known=sample.knownSites[part],width=preview_->partitions[part].width;
        if(role==Qt::DisplayRole)return known?"Data":"Absent";
        if(role==Qt::UserRole || role==Qt::UserRole+1)return double(known)/width;
        if(role==Qt::ToolTipRole){
            if(known)return QString("%1 of %2 columns with known data").arg(known).arg(width);
            const QStringList reasons{"no matched row","gaps only","unknown symbols only","data"};
            return QString("No known data: %1").arg(reasons.value(int(sample.coverage[part])));
        }
        return {};
    }
private:
    const ConcatenationPreview* preview_=nullptr;
    QStringList headers_;
};

class CoverageTables final : public QWidget {
public:
    explicit CoverageTables(QWidget* parent,const Document* source=nullptr) : QWidget(parent), source_(source) {
        auto* layout=new QVBoxLayout(this);
        layout->setContentsMargins(0,0,0,0);
        summary_=new QLabel(this);
        summary_->setObjectName("concatenationSummary");
        summary_->setWordWrap(true);
        summary_->setTextFormat(Qt::PlainText);
        summary_->setToolTip("Missingness includes gaps, unknown symbols and cells padded in the alignment.");
        layout->addWidget(summary_);
        auto* inset=new QHBoxLayout;
        layout->addLayout(inset);
        const auto make_toggle=[&](const QString& name,const char* id) {
            auto* button=new QToolButton(this);
            button->setObjectName(id);button->setText(name);
            button->setCheckable(true);button->setArrowType(Qt::RightArrow);
            button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
            inset->addWidget(button);
            return button;
        };
        occupancyToggle_=make_toggle("Samples by number of partitions with data","sampleCoverageToggle");
        detailToggle_=make_toggle("Partition diagnostics","partitionDiagnosticsToggle");
        detailToggle_->setToolTip("Find sparsely sampled partitions and groups of partitions linked by shared samples.");
        inset->addStretch();
        const auto make_table=[&](const char* id) {
            auto* table=new QTableWidget(this);
            table->setObjectName(id);
            table->verticalHeader()->hide();
            table->setEditTriggers(QAbstractItemView::NoEditTriggers);
            return table;
        };
        occupancy_=make_table("partitionCounts");
        occupancy_->setMaximumSize(380,140);
        details_=make_table("partitionDiagnostics");
        details_->setMaximumHeight(150);
        for (auto [toggle,table]:{std::pair{occupancyToggle_,occupancy_},std::pair{detailToggle_,details_}}) {
            layout->addWidget(table);table->hide();
            table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
            connect(toggle,&QToolButton::toggled,this,[this,toggle,table](bool expanded) {
                toggle->setArrowType(expanded?Qt::DownArrow:Qt::RightArrow);
                table->setVisible(expanded && data_);
            });
        }
        filter_=new QLineEdit(this);
        filter_->setObjectName("sampleNameFilter");
        filter_->setPlaceholderText("Filter preview by sample name");
        filter_->setClearButtonEnabled(true);
        filter_->setToolTip("Show matching names in this table. The alignment and exports include all retained samples.");
        layout->addWidget(filter_);
        grid_=new QTableView(this);
        grid_->setObjectName("sampleOccupancy");
        grid_->verticalHeader()->hide();
        matrix_=new CoverageModel(grid_);
        auto* proxy=new QSortFilterProxyModel(grid_);
        proxy->setSourceModel(matrix_);
        proxy->setFilterKeyColumn(0);
        proxy->setFilterCaseSensitivity(Qt::CaseInsensitive);
        proxy->setSortRole(Qt::UserRole+1);
        grid_->setModel(proxy);
        grid_->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft|Qt::AlignVCenter);
        grid_->horizontalHeader()->setTextElideMode(Qt::ElideRight);
        grid_->horizontalHeader()->setSortIndicator(-1,Qt::AscendingOrder);
        grid_->setSortingEnabled(true);
        connect(filter_,&QLineEdit::textChanged,proxy,&QSortFilterProxyModel::setFilterFixedString);
        grid_->setItemDelegate(new CoverageDelegate(grid_));
        grid_->setToolTip("Blue bars show the fraction of a partition with known data. Gaps and unknown-only samples are absent.");
        layout->addWidget(grid_,1);
        auto* commands=new QHBoxLayout;
        layout->addLayout(commands);
        copy_=new QPushButton("Copy table",this);
        save_=new QPushButton("Save table…",this);
        copy_->setToolTip("Copy all retained samples as tab-separated text.");
        save_->setToolTip("Save the complete coverage matrix, sample counts and partition diagnostics as XLSX, TSV or CSV.");
        commands->addWidget(copy_);commands->addWidget(save_);commands->addStretch();
        connect(copy_,&QPushButton::clicked,this,[this] {
            try { QApplication::clipboard()->setText(QString::fromUtf8(report_delimited({matrix_report()}))); }
            catch (const std::exception& e) { warn(this,e); }
        });
        connect(save_,&QPushButton::clicked,this,[this] {
            try {
                const auto path=choose_table_path(this,"partition-coverage.xlsx",source_);
                if (path.isEmpty()) return;
                const auto bytes=report_bytes(path,{matrix_report(),occupancy_report(),detail_report()});
                const auto error=write_export_atomic(path,OutputFormat::Table,source_,
                    [&](auto& out){out.write(bytes.constData(),bytes.size());});
                if (!error.isEmpty()) QMessageBox::warning(this,"Save partition coverage",error);
            } catch (const std::exception& e) { warn(this,e); }
        });
    }

    void reset() {
        data_=nullptr;
        summary_->clear();
        matrix_->set_preview(nullptr);
        occupancy_->hide();details_->hide();
        occupancyToggle_->setEnabled(false);detailToggle_->setEnabled(false);
        copy_->setEnabled(false);save_->setEnabled(false);
    }
    void show_coverage(const ConcatenationPreview& coverage,QStringList notes={}) {
        data_=&coverage;
        const auto count=coverage.samples.size();
        const auto partitions=coverage.partitions.size();
        summary_->setText(QString("%1 partitions · %2 columns · %3 samples · %4 missing · %5 samples with data in every partition")
            .arg(partitions).arg(coverage.width).arg(count)
            .arg(count?percent(coverage.missingPercent):QString("—")).arg(coverage.occupancy.back()));
        if (coverage.filteredSamples) notes<<QString("%1 samples excluded by the coverage filter.").arg(coverage.filteredSamples);
        if (coverage.occupancy.front()) notes<<QString("%1 retained samples have no known data.").arg(coverage.occupancy.front());
        if (coverage.connectedGroups>1)
            notes<<QString("%1 groups of partitions have no samples connecting them. See Partition diagnostics.").arg(coverage.connectedGroups);
        if (!notes.isEmpty()) summary_->setText(summary_->text()+"\n"+notes.join("\n"));
        fill_table(occupancy_,occupancy_rows());
        fill_table(details_,detail_rows());
        occupancyToggle_->setEnabled(true);detailToggle_->setEnabled(true);
        occupancy_->setVisible(occupancyToggle_->isChecked());details_->setVisible(detailToggle_->isChecked());
        matrix_->set_preview(data_,matrix_headers());
        grid_->setColumnWidth(0,180);
        copy_->setEnabled(count!=0);save_->setEnabled(true);
    }
private:
    static QString percent(double value) {return QString::number(value,'f',1)+"%";}
    static void fill_table(QTableWidget* table,const TextTable& rows) {
        table->setColumnCount(rows.front().size());
        table->setHorizontalHeaderLabels(rows.front());
        table->setRowCount(static_cast<int>(rows.size()-1));
        for (std::size_t i=1;i<rows.size();++i)
            for (int j=0;j<rows[i].size();++j)
                table->setItem(static_cast<int>(i-1),j,new QTableWidgetItem(rows[i][j]));
    }
    QStringList matrix_headers() const {
        QStringList headings{"Sample"};
        std::size_t start=0;
        for (const auto& part:data_->partitions) {
            headings<<label(part.name)+" · "+coordinates(start,part.width);
            start+=part.width;
        }
        return headings;
    }
    TableSheet matrix_report() const {
        TableSheet report{"Sample coverage",{matrix_headers()}};
        for (const auto& sample:data_->samples) {
            QStringList row{label(sample.name)};
            for (std::size_t j=0;j<sample.knownSites.size();++j) {
                const auto known=sample.knownSites[j];
                row<<(known?QString("Data (%1/%2)").arg(known).arg(data_->partitions[j].width):QString("Absent"));
            }
            report.rows.push_back(std::move(row));
        }
        return report;
    }
    TextTable occupancy_rows() const {
        TextTable rows{{"Partitions with data","Samples"}};
        for (std::size_t i=1;i<data_->occupancy.size();++i)
            rows.push_back({QString::number(i),QString::number(data_->occupancy[i])});
        return rows;
    }
    TextTable detail_rows() const {
        TextTable rows{{"Partition","Columns","Samples with data","Missing cells","Shared-sample group"}};
        for (std::size_t i=0;i<data_->partitions.size();++i)
            rows.push_back({label(data_->partitions[i].name),QString::number(data_->partitions[i].width),
                QString::number(data_->samplesWithData[i]),data_->samples.empty()?QString("—"):percent(data_->partitionMissingPercent[i]),
                data_->connectedGroup[i]?QString::number(data_->connectedGroup[i]):QString("No data")});
        return rows;
    }
    TableSheet occupancy_report() const { return {"Sample counts",occupancy_rows(),{0,1}}; }
    TableSheet detail_report() const { return {"Partition diagnostics",detail_rows(),{1,2}}; }
    const Document* source_;
    const ConcatenationPreview* data_=nullptr;
    QLabel* summary_;
    QToolButton *occupancyToggle_,*detailToggle_;
    QLineEdit* filter_;
    QTableWidget *occupancy_,*details_;
    QTableView* grid_;
    CoverageModel* matrix_;
    QPushButton *copy_,*save_;
};

class ConcatenationDialog final : public QDialog {
public:
    ConcatenationDialog(QWidget* parent,FastaImport initial,std::shared_ptr<const Document> current)
        : QDialog(parent),current_(std::move(current)) {
        setWindowTitle("Concatenate alignments");
        setObjectName("concatenationDialog");
        resize(850,640);
        auto* layout=new QVBoxLayout(this);
        includeCurrent_=new QCheckBox("Include current alignment",this);
        includeCurrent_->setObjectName("includeCurrentAlignment");
        includeCurrent_->setToolTip("Add the current alignment and any partitions it already contains.");
        includeCurrent_->setEnabled(bool(current_));
        includeCurrent_->setChecked(bool(current_));
        layout->addWidget(includeCurrent_);
        auto* inputHint=new QLabel("Drop alignment files here or click Browse. Drag to set partition order. Double-click to rename partition.",this);
        inputHint->setWordWrap(true);layout->addWidget(inputHint);
        list_=new InputList(this);list_->setObjectName("inputAlignments");layout->addWidget(list_,1);
        auto* actions=new QHBoxLayout;
        const auto button=[&](const QString& name,const QString& tip) {
            auto* b=new QPushButton(name,this);b->setToolTip(tip);actions->addWidget(b);return b;
        };
        auto* browse=button("Browse…","Add FASTA or .kleio files to this list. You can add more files in separate batches.");
        auto* remove=button("Remove","Remove the selected block from the preview. The input files stay on disk.");
        auto* up=button("Move up","Place the selected block before the one above it.");
        auto* down=button("Move down","Place the selected block after the one below it.");
        auto* clear=button("Clear all","Remove every input partition from this preview.");
        actions->addStretch();layout->addLayout(actions);
        auto* form=new QFormLayout;
        molecule_=new QComboBox(this);molecule_->addItems({"Nucleotide","Protein"});
        auto startsProtein=initial==FastaImport::ProteinAndMasks;
        if (current_) {
            const auto& rows=current_->rows();
            if (std::none_of(rows.begin(),rows.end(),[](const auto& row){return row.kind==RowKind::Nucleotide;})&&
                std::any_of(rows.begin(),rows.end(),[](const auto& row){return row.kind==RowKind::Protein;}))
                startsProtein=true;
        }
        molecule_->setCurrentIndex(startsProtein);
        molecule_->setToolTip("Choose how to read FASTA files and which rows to take from Kleiotide sessions.");
        form->addRow("Molecule type",molecule_);
        mode_=new QComboBox(this);mode_->setObjectName("sampleMatching");
        mode_->addItems({"Exact sequence names","Identifier within sequence name","Mapping table"});
        mode_->setToolTip("Use the full name, a field within the name, or a table to identify the same sample across files.");
        form->addRow("Match samples by",mode_);
        separator_=new QComboBox(this);separator_->setObjectName("identifierSeparator");separator_->addItems({"Whitespace","Underscore","Custom separator"});separator_->setCurrentIndex(1);
        custom_=new QLineEdit(this);custom_->setObjectName("customIdentifierSeparator");
        custom_->setAccessibleName("Literal separator");
        separator_->setSizeAdjustPolicy(QComboBox::AdjustToContents);
        separator_->setSizePolicy(QSizePolicy::Fixed,QSizePolicy::Fixed);
        separator_->setToolTip("Choose the text that splits a sequence name into fields.");
        custom_->setFixedWidth(QFontMetrics(custom_->font()).horizontalAdvance("MMMMM")+12);
        custom_->setToolTip("Type the exact characters between fields. For example, :: splits ABC::12 into ABC and 12.");
        field_=new QSpinBox(this);field_->setObjectName("identifierField");field_->setRange(1,10000);field_->setValue(1);
        field_->setToolTip("Count fields from the start of the full header. Repeated whitespace counts as one separator.");
        identifier_=new QWidget(this);auto* identifierLayout=new QHBoxLayout(identifier_);
        identifierLayout->setContentsMargins(0,0,0,0);
        identifierLayout->addWidget(separator_);
        customLabel_=new QLabel("Literal separator",identifier_);
        customLabel_->setBuddy(custom_);
        customLabel_->setToolTip(custom_->toolTip());
        identifierLayout->addWidget(customLabel_);identifierLayout->addWidget(custom_);
        identifierLayout->addWidget(new QLabel("Field number",this));identifierLayout->addWidget(field_);
        identifierLayout->addStretch();
        form->addRow("Field separator",identifier_);
        identifierPreview_=new QLabel(this);
        identifierPreview_->setObjectName("identifierPreview");
        identifierPreview_->setTextFormat(Qt::RichText);
        identifierPreview_->setWordWrap(true);
        form->addRow("Identifier preview",identifierPreview_);
        tableOptions_=new QWidget(this);auto* options=new QHBoxLayout(tableOptions_);options->setContentsMargins(0,0,0,0);
        auto* load=new QPushButton("Load TSV, CSV or XLSX…",this);
        auto* configure=new QPushButton("Choose columns…",this);
        load->setToolTip("Load a table that links sequence names in each partition to a single output sample name.");
        configure->setToolTip("Choose the output-name column and the column containing names for each partition.");
        options->addWidget(load);options->addWidget(configure);options->addStretch();
        form->addRow("Mapping table",tableOptions_);
        auto* filter=new QHBoxLayout;
        minimumEnabled_=new QCheckBox("Exclude samples present in fewer than",this);
        minimumEnabled_->setObjectName("minimumPartitionFilter");
        minimumEnabled_->setToolTip("Keep only samples with data in at least this many partitions. Gaps and unknown-only segments do not count.");
        minimum_=new QSpinBox(this);minimum_->setObjectName("minimumPartitions");
        minimum_->setRange(1,1);minimum_->setEnabled(false);
        minimum_->setToolTip("Minimum number of partitions with known sequence data for each retained sample.");
        filter->addWidget(minimumEnabled_);filter->addWidget(minimum_);filter->addWidget(new QLabel("partitions",this));
        filter->addStretch();form->addRow(filter);
        layout->addLayout(form);
        notice_=new QLabel(this);notice_->setObjectName("concatenationNotice");notice_->setWordWrap(true);
        notice_->setTextFormat(Qt::PlainText);notice_->setTextInteractionFlags(Qt::TextSelectableByMouse);notice_->hide();
        layout->addWidget(notice_);
        coverage_=new CoverageTables(this);layout->addWidget(coverage_,2);
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Cancel,this);
        open_=buttons->addButton("Open concatenated alignment",QDialogButtonBox::AcceptRole);
        open_->setObjectName("openConcatenatedAlignment");
        auto* save=buttons->addButton("Save partition scheme…",QDialogButtonBox::ActionRole);
        export_=save;
        open_->setToolTip("Open a new alignment containing these partitions and retained samples.");
        save->setToolTip("Save the partition names and column ranges as RAxML-style text.");
        buttons->button(QDialogButtonBox::Cancel)->setToolTip("Close this preview without creating an alignment.");
        layout->addWidget(buttons);
        QObject::connect(buttons,&QDialogButtonBox::rejected,this,&QDialog::reject);
        QObject::connect(open_,&QPushButton::clicked,this,[this]{
            try {
                if (preview_) {
                    result=std::make_shared<Document>(concatenate_alignments(inputs_,*preview_));
                    accept();
                }
            } catch (const std::exception& error) { warn(this,error); }
        });
        QObject::connect(save,&QPushButton::clicked,this,[this]{
            try {
                if (preview_) save_scheme(this,partition_scheme(preview_->partitions,preview_->molecule,PartitionFormat::Raxml),false);
            } catch (const std::exception& error) { warn(this,error); }
        });
        list_->dropped=[this](const auto& files){add_files(files);};
        list_->reordered=[this]{QTimer::singleShot(0,this,[this]{refresh(false);});};
        QObject::connect(browse,&QPushButton::clicked,this,[this]{
            add_files(choose_open_files(this,"Add input alignments",{},
                "Alignments (*.fa *.fna *.fasta *.fas *.faa *.txt *.kleio);;All files (*)"));
        });
        QObject::connect(remove,&QPushButton::clicked,this,[this]{
            if (!list_->currentItem()) return;
            delete list_->takeItem(list_->currentRow());
            if (!has_current_input()) {
                const QSignalBlocker quiet(includeCurrent_);
                includeCurrent_->setChecked(false);
            }
            refresh(loading_);
        });
        QObject::connect(clear,&QPushButton::clicked,this,[this]{
            if (list_->count() && QMessageBox::question(this,"Clear all partitions?",
                "This removes all partitions from the list. The source files will stay on disk.",
                QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)==QMessageBox::Yes) {
                const QSignalBlocker quiet(includeCurrent_);
                includeCurrent_->setChecked(false);
                list_->clear();mappingCols_.clear();refresh(true);
            }
        });
        const auto updateActions=[this,remove,up,down,clear]{
            const auto row=list_->currentRow();
            remove->setEnabled(row>=0);
            up->setEnabled(row>0);
            down->setEnabled(row>=0&&row+1<list_->count());
            clear->setEnabled(list_->count()>0);
        };
        QObject::connect(list_,&QListWidget::currentRowChanged,this,updateActions);
        QObject::connect(list_->model(),&QAbstractItemModel::rowsInserted,this,updateActions);
        QObject::connect(list_->model(),&QAbstractItemModel::rowsRemoved,this,updateActions);
        QObject::connect(list_->model(),&QAbstractItemModel::modelReset,this,updateActions);
        updateActions();
        QObject::connect(up,&QPushButton::clicked,this,[this]{move(-1);});
        QObject::connect(down,&QPushButton::clicked,this,[this]{move(1);});
        QObject::connect(list_->model(),&QAbstractItemModel::rowsMoved,this,[this]{refresh(false);});
        QObject::connect(list_,&QListWidget::itemChanged,this,[this]{refresh(false);});
        QObject::connect(molecule_,&QComboBox::currentIndexChanged,this,[this]{refresh(true);});
        QObject::connect(mode_,&QComboBox::currentIndexChanged,this,[this]{refresh(false);});
        QObject::connect(separator_,&QComboBox::currentIndexChanged,this,[this]{refresh(false);});
        QObject::connect(custom_,&QLineEdit::textChanged,this,[this]{refresh(false);});
        QObject::connect(field_,&QSpinBox::valueChanged,this,[this]{refresh(false);});
        QObject::connect(minimumEnabled_,&QCheckBox::toggled,this,[this]{refresh(false);});
        QObject::connect(minimum_,&QSpinBox::valueChanged,this,[this]{refresh(false);});
        QObject::connect(load,&QPushButton::clicked,this,[this]{
            try {
                if (const auto text=load_table_file(this,"Load sample mapping")) {
                    table_=parse_text_table(*text);assign_columns();
                }
            } catch (const std::exception& error) { warn(this,error); }
            refresh(false);
        });
        QObject::connect(configure,&QPushButton::clicked,this,[this]{assign_columns();refresh(false);});
        QObject::connect(includeCurrent_,&QCheckBox::toggled,this,[this](bool include){
            if (include) add_current_input();
            else for (int i=list_->count()-1;i>=0;--i)
                if (list_->item(i)->data(sourceKey).toString()=="current") delete list_->takeItem(i);
            refresh(true);
        });
        form_=form;
        if (includeCurrent_->isChecked()) add_current_input();
        refresh(true);
    }
    ~ConcatenationDialog() override { if (cancel_) cancel_->store(true); }
    std::shared_ptr<Document> result;
private:
    struct Leaf { QString key,name;std::shared_ptr<const Document> document;QString error; };
    bool has_current_input() const {
        for (int i=0;i<list_->count();++i)
            if (list_->item(i)->data(sourceKey).toString()=="current") return true;
        return false;
    }
    void add_current_input() {
        auto* item=new QListWidgetItem("Current alignment");
        item->setFlags(item->flags()|Qt::ItemIsEditable);
        item->setData(sourceKey,"current");
        item->setData(leafKey,"current");
        item->setToolTip("Snapshot of the current alignment");
        list_->insertItem(0,item);
    }
    void add_files(const QStringList& files) {
        if (files.isEmpty()) return;
        for (const auto& file : files) {
            auto* item=new QListWidgetItem(style()->standardIcon(QStyle::SP_FileIcon),QFileInfo(file).completeBaseName(),list_);
            item->setFlags(item->flags()|Qt::ItemIsEditable);
            const auto key=QString::number(++nextInput_);
            item->setData(inputPath,file);
            item->setData(leafKey,key);
            item->setData(sourceKey,key);
            item->setToolTip(file);
        }
        refresh(true);
    }
    void move(int delta) {
        const auto row=list_->currentRow(),target=row+delta;
        if (row<0 || target<0 || target>=list_->count()) return;
        auto* item=list_->takeItem(row);
        list_->insertItem(target,item);list_->setCurrentItem(item);
        refresh(false);
    }
    RowKind molecule() const { return molecule_->currentIndex()?RowKind::Protein:RowKind::Nucleotide; }
    void load_inputs() {
        if (cancel_) cancel_->store(true);
        const auto generation=++loadGeneration_;
        leaves_.clear();
        if (!list_->count()) { loading_=false;refresh(false);return; }
        loading_=true;
        show_notice("Reading input alignments…",false,true);
        std::vector<std::pair<QString,QString>> sources;
        QSet<QString> seen;
        for (int i=0;i<list_->count();++i) {
            const auto* item=list_->item(i);
            const auto key=item->data(sourceKey).toString();
            if (!seen.contains(key)) sources.push_back({key,item->data(inputPath).toString()});
            seen.insert(key);
        }
        using Loaded=QHash<QString,std::vector<Leaf>>;
        auto* watcher=new QFutureWatcher<Loaded>(this);
        QObject::connect(watcher,&QFutureWatcher<Loaded>::finished,this,[this,watcher,generation]{
            const auto loaded=watcher->result();
            watcher->deleteLater();
            if (generation!=loadGeneration_) return;
            loading_=false;
            {
                const QSignalBlocker quiet(list_);
                for (int slot=0;slot<list_->count();++slot) {
                    auto* item=list_->item(slot);
                    const auto key=item->data(sourceKey).toString(),leaf=item->data(leafKey).toString();
                    const auto items=loaded.value(key);
                    if (leaf==key && !items.empty() && items.front().key!=key) {
                        const auto path=item->data(inputPath).toString();
                        delete list_->takeItem(slot);
                        for (const auto& part : items) {
                            auto* block=new QListWidgetItem(style()->standardIcon(QStyle::SP_FileIcon),part.name);
                            block->setFlags(block->flags()|Qt::ItemIsEditable);
                            block->setData(inputPath,path);block->setToolTip(path.isEmpty()?QString("Current alignment"):path);
                            block->setData(sourceKey,key);block->setData(leafKey,part.key);
                            list_->insertItem(slot++,block);
                        }
                        --slot;
                    }
                }
            }
            for (auto it=loaded.cbegin();it!=loaded.cend();++it)
                for (const auto& leaf : it.value()) leaves_.insert(leaf.key,leaf);
            refresh(false);
        });
        const auto type=molecule()==RowKind::Protein?FastaImport::ProteinAndMasks:FastaImport::NucleotideAndMasks;
        cancel_=std::make_shared<std::atomic_bool>(false);
        const auto cancel=cancel_;
        watcher->setFuture(QtConcurrent::run([sources=std::move(sources),type,cancel,current=current_] {
            Loaded loaded;
            for (const auto& [key,path] : sources) {
                if (cancel->load()) break;
                try {
                    std::shared_ptr<const Document> doc=current;
                    if (key!="current") {
#ifdef _WIN32
                        std::ifstream file(std::filesystem::path(path.toStdWString()),std::ios::binary);
#else
                        std::ifstream file(std::filesystem::path(path.toStdString()),std::ios::binary);
#endif
                        if (!file) throw std::runtime_error("Could not open "+path.toStdString());
                        auto loadedDoc=std::make_shared<Document>();
                        if (QFileInfo(path).suffix().compare("kleio",Qt::CaseInsensitive)==0)
                            *loadedDoc=std::move(read_session(file).document);
                        else loadedDoc->load(read_fasta(file,[cancel]{return cancel->load();},type));
                        doc=std::move(loadedDoc);
                    }
                    if (doc->partitions().empty()) loaded[key].push_back({key,{},std::move(doc),{}});
                    else for (const auto& part : doc->partitions()) {
                        if (cancel->load()) return loaded;
                        loaded[key].push_back({key+"/"+QString::number(part.id),label(part.name),
                            std::make_shared<Document>(doc->partition_document(part.id)),{}});
                    }
                } catch (const std::exception& error) {
                    loaded[key]={{key,{},nullptr,QString::fromUtf8(error.what())}};
                }
            }
            return loaded;
        }));
    }
    std::vector<Leaf> ordered() const {
        std::vector<Leaf> orderedLeaves;
        for (int i=0;i<list_->count();++i) {
            const auto* item=list_->item(i);
            const auto key=item->data(leafKey).toString();
            auto leaf=leaves_.value(key);
            if (!leaf.document) {
                const auto error=leaves_.value(item->data(sourceKey).toString()).error;
                throw std::invalid_argument((item->text()+": "+(error.isEmpty()?"Remove this entry and add it again.":error)).toStdString());
            }
            leaf.name=item->text();
            orderedLeaves.push_back(std::move(leaf));
        }
        return orderedLeaves;
    }
    void assign_columns() {
        if (table_.empty()) return;
        std::vector<Leaf> inputs;
        try { inputs=ordered(); } catch (const std::exception& e) { warn(this,e);return; }
        int width=0;for (const auto& row : table_) width=std::max(width,static_cast<int>(row.size()));
        QDialog dialog(this);dialog.setWindowTitle("Mapping table columns");
        QFormLayout form(&dialog);
        QCheckBox headers("First row contains headers",&dialog);headers.setChecked(hasHeaders_);headers.setToolTip("Use the first row as column titles and skip it when matching samples.");form.addRow(&headers);
        QComboBox output(&dialog);output.setToolTip("Use this column for the sequence names in the concatenated alignment.");form.addRow("Output sample name",&output);
        std::vector<QComboBox*> boxes;
        for (const auto& input : inputs) {
            auto* box=new QComboBox(&dialog);box->setToolTip("Choose the column containing the original sequence names for this partition.");boxes.push_back(box);form.addRow(input.name,box);
        }
        const auto fill=[&](QComboBox& box,int selected) {
            box.clear();
            for (int i=0;i<width;++i) {
                const auto name=headers.isChecked()?table_.front().value(i):QString{};
                box.addItem(name.isEmpty()?QString("Column %1").arg(i+1):QString("%1 · %2").arg(i+1).arg(name));
            }
            box.setCurrentIndex(std::clamp(selected,0,width-1));
        };
        fill(output,outputColumn_);
        for (std::size_t i=0;i<inputs.size();++i) fill(*boxes[i],mappingCols_.value(inputs[i].key,static_cast<int>(i)+1));
        QObject::connect(&headers,&QCheckBox::toggled,&dialog,[&]{
            fill(output,output.currentIndex());for(auto* box:boxes)fill(*box,box->currentIndex());
        });
        QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);form.addRow(&buttons);
        QObject::connect(&buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        QObject::connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        if (dialog.exec()!=QDialog::Accepted) return;
        hasHeaders_=headers.isChecked();outputColumn_=output.currentIndex();
        for (std::size_t i=0;i<inputs.size();++i) mappingCols_[inputs[i].key]=boxes[i]->currentIndex();
    }
    void refresh(bool reload) {
        const bool identifying=mode_->currentIndex()==1;
        form_->setRowVisible(identifier_,identifying);
        identifierPreview_->clear();
        form_->setRowVisible(identifierPreview_,false);
        const bool literal=separator_->currentIndex()==2;
        customLabel_->setVisible(literal);custom_->setVisible(literal);
        form_->setRowVisible(tableOptions_,mode_->currentIndex()==2);
        const QSignalBlocker block(minimum_);
        minimum_->setMaximum(std::max(1,list_->count()));
        minimumEnabled_->setEnabled(list_->count()>=2);
        minimum_->setEnabled(minimumEnabled_->isChecked()&&list_->count()>=2);
        coverage_->reset();preview_.reset();open_->setEnabled(false);export_->setEnabled(false);
        notice_->hide();inputs_.clear();
        if (reload) { load_inputs();return; }
        if (loading_) { show_notice("Reading input alignments…",false,true);return; }
        if (identifying && list_->count()) {
            QStringList samples;
            for (int i=0;i<std::min(3,list_->count());++i) {
                const auto* item=list_->item(i);
                const auto source=leaves_.value(item->data(leafKey).toString()).document;
                if (!source) continue;
                QStringList names;
                for (const auto& row:source->rows()) {
                    if (row.kind!=molecule()) continue;
                    const auto name=label(row.name);
                    const auto found=identifier_range(name,separator_->currentIndex(),custom_->text(),field_->value()-1);
                    names<<(found?name.left(found->start).toHtmlEscaped()+
                        "<span style='background-color:#b5dcfc;color:#153a58'>"+name.mid(found->start,found->length).toHtmlEscaped()+
                        "</span>"+name.mid(found->start+found->length).toHtmlEscaped():
                        name.toHtmlEscaped()+" <i>(no identifier)</i>");
                    if (names.size()==3) break;
                }
                samples<<QString("<b>%1</b> · %2").arg(item->text().toHtmlEscaped(),names.join(" · "));
            }
            if (!samples.empty()) {
                identifierPreview_->setText(samples.join("<br>"));
                form_->setRowVisible(identifierPreview_,true);
            }
        }
        if (list_->count()<2) { show_notice("Add at least two partitions to preview the alignment.",false,true);return; }
        try {
            const auto orderedInputs=ordered();
            for (const auto& input : orderedInputs) inputs_.push_back({input.name.toStdString(),input.document.get()});
            std::optional<std::vector<std::vector<std::string>>> mapping;
            SampleIdentifier extractor;
            if (mode_->currentIndex()==1) {
                const auto separator=separator_->currentIndex();
                const auto token=custom_->text();
                const auto position=field_->value()-1;
                if (separator==2 && token.isEmpty()) throw std::invalid_argument("Enter a custom separator.");
                extractor=[separator,token,position](std::size_t,std::string_view name) {
                    return identifier_text(QString::fromUtf8(name.data(),name.size()),separator,token,position).toStdString();
                };
            } else if (mode_->currentIndex()==2) {
                if (table_.empty() || outputColumn_<0) throw std::invalid_argument("Load a mapping table and choose columns.");
                mapping.emplace();
                for (std::size_t i=hasHeaders_?1:0;i<table_.size();++i) {
                    const auto& row=table_[i];
                    std::vector<std::string> fields{row.value(outputColumn_).toStdString()};
                    for (const auto& input : orderedInputs) {
                        if (!mappingCols_.contains(input.key)) throw std::invalid_argument("Choose a source column for each input.");
                        fields.push_back(row.value(mappingCols_[input.key]).toStdString());
                    }
                    mapping->push_back(std::move(fields));
                }
            }
            preview_=preview_concatenation(inputs_,molecule(),mapping,extractor,
                minimumEnabled_->isChecked()?static_cast<std::size_t>(minimum_->value()):0);
            const auto& value=*preview_;
            if (value.partitions.size()>=static_cast<std::size_t>(std::numeric_limits<int>::max()))
                throw std::length_error("Too many partitions to display in the preview.");
            QStringList notes,isolated;
            for (std::size_t i=0;i<value.partitions.size();++i) {
                const auto& part=value.partitions[i];
                if (!value.hasSharedData[i]) isolated.push_back(label(part.name));
                if (value.excluded[i] || value.unmapped[i] || value.ragged[i])
                    notes<<QString("%1 · %2 excluded, %3 unmapped%4").arg(label(part.name))
                        .arg(value.excluded[i]).arg(value.unmapped[i]).arg(value.ragged[i]?" · short rows padded":"");
            }
            coverage_->show_coverage(value,notes);
            if (value.samples.empty()) show_notice("No samples meet the minimum partition requirement.",true);
            else if (!isolated.isEmpty())
                show_notice("No samples with known data shared with another partition: "+isolated.join(", ")+". Check the sample matching settings.",false);
            open_->setEnabled(!value.samples.empty());export_->setEnabled(!value.samples.empty());
        } catch (const std::exception& error) { show_notice(QString::fromUtf8(error.what()),true); }
    }
    void show_notice(const QString& text,bool error,bool neutral=false) {
        notice_->setStyleSheet(neutral?QString{}:error?"background:#fce0e1;color:#781c25;padding:5px;":
            "background:#fff0cc;color:#684800;padding:5px;");
        notice_->setText((neutral?QString{}:error?QString("Cannot concatenate: "):QString("Warning: "))+text);
        notice_->show();
    }
    InputList* list_;
    QComboBox *molecule_,*mode_,*separator_;
    QLineEdit* custom_;
    QSpinBox *field_,*minimum_;
    QFormLayout* form_;
    QWidget *identifier_,*tableOptions_;
    QCheckBox *minimumEnabled_,*includeCurrent_;
    QLabel *notice_,*customLabel_,*identifierPreview_;
    CoverageTables* coverage_;
    QPushButton *open_,*export_;
    QHash<QString,Leaf> leaves_;
    QHash<QString,int> mappingCols_;
    int outputColumn_=-1,nextInput_=0;
    bool hasHeaders_=true,loading_=false;
    unsigned loadGeneration_=0;
    std::shared_ptr<std::atomic_bool> cancel_;
    std::shared_ptr<const Document> current_;
    TextTable table_;
    Inputs inputs_;
    std::optional<ConcatenationPreview> preview_;
};
}

std::shared_ptr<Document> concatenate_dialog(QWidget* parent,FastaImport type,const Document& current) {
    std::shared_ptr<const Document> snapshot;
    if (current.columns()) {
        std::vector<SequenceId> rows;
        rows.reserve(current.rows().size());
        for (const auto& row:current.rows()) rows.push_back(row.id);
        snapshot=std::make_shared<Document>(current.subset(rows));
    }
    ConcatenationDialog dialog(parent,type,std::move(snapshot));
    return dialog.exec()==QDialog::Accepted?std::move(dialog.result):nullptr;
}

std::optional<std::vector<PartitionId>> choose_partition_scope(
        QWidget* parent,const Document& document,const QString& title,bool multiple,
        std::optional<PartitionId> initial) {
    if (document.partitions().empty()) return std::vector<PartitionId>{};
    if (!multiple) {
        if (document.partitions().size()==1) return std::vector<PartitionId>{document.partitions().front().id};
        QStringList names;
        int preferred=0;
        for (const auto& part : document.partitions()) {
            if (initial==part.id) preferred=names.size();
            names.push_back(label(part.name));
        }
        bool ok=false;
        const auto answer=QInputDialog::getItem(parent,title,"Partition",names,preferred,false,&ok);
        if (!ok) return {};
        return std::vector<PartitionId>{document.partitions()[names.indexOf(answer)].id};
    }
    QDialog dialog(parent);dialog.setWindowTitle(title);dialog.setObjectName("partitionScopeDialog");
    QVBoxLayout layout(&dialog);
    QLabel scopeHint("Choose which partitions this operation should use.",&dialog);
    layout.addWidget(&scopeHint);
    QCheckBox all("All partitions",&dialog);all.setChecked(true);layout.addWidget(&all);
    all.setToolTip("Check every partition at once, or clear them to choose individually.");
    QListWidget list(&dialog);list.setObjectName("partitionScopeList");layout.addWidget(&list);
    list.setToolTip("Check each partition to include it. The numbers show its alignment columns.");
    for (const auto& part : document.partitions()) {
        const auto range=document.partition_range(part.id);
        auto* item=new QListWidgetItem(label(part.name)+" · "+coordinates(range.start,range.width),&list);
        item->setCheckState(Qt::Checked);
    }
    QDialogButtonBox buttons(QDialogButtonBox::Ok|QDialogButtonBox::Cancel,&dialog);layout.addWidget(&buttons);
    QObject::connect(&all,&QCheckBox::toggled,&dialog,[&](bool checked){
        QSignalBlocker block(&list);
        for (int i=0;i<list.count();++i) list.item(i)->setCheckState(checked?Qt::Checked:Qt::Unchecked);
        buttons.button(QDialogButtonBox::Ok)->setEnabled(checked);
    });
    QObject::connect(&list,&QListWidget::itemChanged,&dialog,[&]{
        int count=0;for(int i=0;i<list.count();++i) count+=list.item(i)->checkState()==Qt::Checked;
        QSignalBlocker block(&all);all.setChecked(count==list.count());
        buttons.button(QDialogButtonBox::Ok)->setEnabled(count>0);
    });
    QObject::connect(&buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    QObject::connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    if (dialog.exec()!=QDialog::Accepted) return {};
    std::vector<PartitionId> selected;
    for (int i=0;i<list.count();++i)
        if (list.item(i)->checkState()==Qt::Checked) selected.push_back(document.partitions()[i].id);
    return selected;
}

bool manage_partitions_dialog(QWidget* parent,Document& document,std::optional<std::size_t> selectedColumn) {
    QDialog dialog(parent);dialog.setWindowTitle("Manage partitions");dialog.setObjectName("managePartitionsDialog");dialog.resize(875,650);
    QVBoxLayout layout(&dialog);
    QLabel hint("Select a partition to move or split it. Double-click its name to rename it. "
                "Hold Ctrl or Shift to select multiple partitions.",&dialog);
    hint.setWordWrap(true);layout.addWidget(&hint);
    QListWidget list(&dialog);list.setSelectionMode(QAbstractItemView::ExtendedSelection);layout.addWidget(&list,1);
    list.setObjectName("managedPartitionList");
    list.setToolTip("Shows each partition’s first and last column in the alignment.");
    QHBoxLayout actions;layout.addLayout(&actions);
    std::vector<SequenceId> ids;for (const auto& row : document.rows()) ids.push_back(row.id);
    auto preview=document.subset(ids);
    QHBoxLayout filter;layout.addLayout(&filter);
    QCheckBox filterEnabled("Exclude samples present in fewer than",&dialog);
    filterEnabled.setObjectName("minimumPartitionFilter");
    filterEnabled.setToolTip("Apply removes samples below the chosen number of partitions with known data. Mask rows stay in the alignment.");
    QSpinBox minimum(&dialog);minimum.setObjectName("minimumPartitions");minimum.setRange(1,1);
    minimum.setToolTip("Gaps and unknown-only blocks do not count as data.");
    QLabel partitionUnits("partitions",&dialog);
    filter.addWidget(&filterEnabled);filter.addWidget(&minimum);filter.addWidget(&partitionUnits);filter.addStretch();
    CoverageTables coverage(&dialog,&document);layout.addWidget(&coverage,2);
    ConcatenationPreview coverageData;
    std::vector<SequenceId> excluded;
    const auto refreshCoverage=[&] {
        const auto count=preview.partitions().size();
        const QSignalBlocker block(&minimum);
        minimum.setMaximum(static_cast<int>(std::max<std::size_t>(1,count)));
        filterEnabled.setEnabled(count!=0);
        minimum.setEnabled(count && filterEnabled.isChecked());
        coverage.reset();
        coverageData=preview_partition_coverage(preview,count&&filterEnabled.isChecked()?minimum.value():0,&excluded);
        if (count) coverage.show_coverage(coverageData);
        coverage.setVisible(count!=0);
    };
    QObject::connect(&filterEnabled,&QCheckBox::toggled,&dialog,refreshCoverage);
    QObject::connect(&minimum,&QSpinBox::valueChanged,&dialog,refreshCoverage);
    const auto refresh=[&]{
        refreshCoverage();
        const auto previous=list.currentItem()?list.currentItem()->data(Qt::UserRole).toULongLong():0;
        QSet<PartitionId> selected;
        for (auto* item:list.selectedItems()) selected.insert(item->data(Qt::UserRole).toULongLong());
        list.clear();
        for (const auto& part : preview.partitions()) {
            const auto range=preview.partition_range(part.id);
            auto* item=new QListWidgetItem(QString("%1 · %2 · %3 columns")
                .arg(label(part.name),coordinates(range.start,range.width)).arg(range.width),&list);
            item->setData(Qt::UserRole,QVariant::fromValue<qulonglong>(part.id));
            if (part.id==previous) list.setCurrentItem(item,QItemSelectionModel::NoUpdate);
            item->setSelected(selected.contains(part.id));
        }
    };
    const auto id=[&]{return list.currentItem()?list.currentItem()->data(Qt::UserRole).toULongLong():0;};
    const auto action=[&](const QString& title,const QString& tip,auto run) {
        auto* button=new QPushButton(title,&dialog);button->setToolTip(tip);actions.addWidget(button);
        QObject::connect(button,&QPushButton::clicked,&dialog,[&,run]{
            try { run();refresh(); } catch(const std::exception& error){warn(&dialog,error);}
        });
        return button;
    };
    const auto name=[&](const QString& title,const QString& proposed) {
        bool ok=false;const auto value=QInputDialog::getText(&dialog,title,"Name",QLineEdit::Normal,proposed,&ok);
        return ok?std::optional<std::string>(value.toStdString()):std::nullopt;
    };
    const auto move=[&](int by) {
        const auto selection=list.selectedItems();
        std::unordered_set<PartitionId> selected;
        for (auto* item:selection) selected.insert(item->data(Qt::UserRole).toULongLong());
        std::vector<PartitionId> order;
        for (const auto& part:preview.partitions()) order.push_back(part.id);
        const auto n=static_cast<int>(order.size());
        for (int i=by<0?1:n-2; i>=0 && i<n; i-=by) {
            const int target=i+by;
            if (selected.contains(order[i]) && !selected.contains(order[target])) std::swap(order[i],order[target]);
        }
        preview.reorder_partitions(order);
    };
    action("Move up","Move the current partition and its columns one position earlier.",[&]{move(-1);});
    action("Move down","Move the current partition and its columns one position later.",[&]{move(1);});
    action("Split…","Start a new partition at a column within the current one.",[&]{
        if (preview.columns()<2) return;
        const auto bounds=id()?preview.partition_range(id()):Document::ColumnRange{0,preview.columns()};
        if (bounds.width<2) return;
        const auto low=static_cast<int>(bounds.start+2),high=static_cast<int>(bounds.start+bounds.width);
        const auto proposed=std::clamp(static_cast<int>(selectedColumn.value_or(bounds.start+1)+1),low,high);
        bool ok=false;
        const auto column=QInputDialog::getInt(&dialog,"Split partition","First column of the new partition",proposed,low,high,1,&ok);
        if (!ok) return;
        QString first="Partition 1";
        for (const auto& part : preview.partitions()) if (part.id==preview.partition_at(column-1)) first=label(part.name);
        const auto left=name("Left partition",first);if (!left) return;
        const auto right=name("New partition",id()?first+" (2)":"Partition 2");
        if (right) preview.split_partition(column-1,*left,*right);
    });
    auto* rename=action("Rename…","Change the current partition’s label.",[&]{
        for (const auto& part : preview.partitions()) if (part.id==id()) {
            if (const auto renamed=name("Rename partition",label(part.name))) preview.rename_partition(id(),*renamed);
            return;
        }
    });
    QObject::connect(&list,&QListWidget::itemDoubleClicked,&dialog,[&](QListWidgetItem* item) {
        list.setCurrentItem(item);rename->click();
    });
    action("Merge…","Combine two adjacent partitions under one name.",[&]{
        const auto selection=list.selectedItems();
        if (selection.size()!=2) throw std::invalid_argument("Select two adjacent partitions.");
        const auto first=std::min(list.row(selection[0]),list.row(selection[1]));
        const auto last=std::max(list.row(selection[0]),list.row(selection[1]));
        if (last!=first+1) throw std::invalid_argument("Select two adjacent partitions.");
        const auto& parts=preview.partitions();
        if (const auto merged=name("Merged partition",label(parts[first].name)+"_"+label(parts[last].name)))
            preview.merge_partitions(parts[first].id,parts[last].id,*merged);
    });
    action("Delete…","Remove the selected partitions and the alignment columns they contain.",[&]{
        std::vector<PartitionId> removed;
        QStringList names;
        std::size_t columns=0;
        for (auto* item:list.selectedItems()) {
            const auto selected=item->data(Qt::UserRole).toULongLong();
            removed.push_back(selected);
            columns+=preview.partition_range(selected).width;
            for (const auto& part:preview.partitions()) if (part.id==selected) names<<label(part.name);
        }
        if (removed.empty()) return;
        QMessageBox confirm(QMessageBox::Question,"Delete selected partitions",
            QString("Delete these selected partitions and their %1 alignment columns? "
                    "Trace links in those columns will also be removed.\n\n%2")
                .arg(columns).arg(names.join("\n")),QMessageBox::Yes|QMessageBox::Cancel,&dialog);
        confirm.setTextFormat(Qt::PlainText);
        confirm.setDefaultButton(QMessageBox::Cancel);
        if (confirm.exec()==QMessageBox::Yes) preview.delete_partitions(removed);
    });
    action("Remove labels…","Turn the alignment into a single block while keeping its columns.",[&]{
        const auto& parts=preview.partitions();
        if (parts.empty()) return;
        const auto code=selected_genetic_code(parts.front().translation);
        const bool mixed=std::any_of(parts.begin(),parts.end(),[&](const auto& part) {
            return selected_genetic_code(part.translation)!=code;
        });
        auto message=QString("Remove all partition labels and keep the alignment columns?");
        if (mixed) message+=QString("\nThe whole alignment will use the %1 genetic code.").arg(label(code.name));
        if (QMessageBox::question(&dialog,"Remove partition labels",message,
                                  QMessageBox::Yes|QMessageBox::Cancel)==QMessageBox::Yes)
            preview.clear_partitions();
    });
    QPushButton importFile("Import partition file…",&dialog);
    importFile.setObjectName("importPartitionFile");
    importFile.setEnabled(preview.columns()!=0);
    importFile.setToolTip("Read a RAxML, RAxML-NG or NEXUS partition file into this preview.");
    layout.addWidget(&importFile,0,Qt::AlignLeft);
    QObject::connect(&importFile,&QPushButton::clicked,&dialog,[&]{
        const auto path=choose_open_file(&dialog,"Import partition file",{},
            "Partition files (*.txt *.part *.partition *.partitions *.nex *.nexus);;All files (*)");
        if (path.isEmpty()) return;
        try {
            QFile file(path);
            if (!file.open(QIODevice::ReadOnly)||file.size()>8*1024*1024)
                throw std::runtime_error("Cannot read the partition file, or it exceeds 8 MiB.");
            const auto text=file.readAll();
            if(file.error()!=QFile::NoError) throw std::runtime_error("Could not finish reading the partition file.");
            preview.replace_partition_scheme(parse_partition_scheme(
                std::string_view(text.constData(),static_cast<std::size_t>(text.size())),preview.columns()));
            list.clearSelection();
            list.setCurrentRow(-1);
            refresh();
        } catch(const std::exception& error) { warn(&dialog,error); }
    });
    QDialogButtonBox buttons(QDialogButtonBox::Apply|QDialogButtonBox::Cancel,&dialog);layout.addWidget(&buttons);
    QObject::connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    QObject::connect(buttons.button(QDialogButtonBox::Apply),&QPushButton::clicked,&dialog,[&]{
        if (!excluded.empty() && QMessageBox::question(&dialog,"Exclude samples",
            QString("Remove %1 samples from the alignment because they have data in too few partitions? You can undo this.")
                .arg(excluded.size()),QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes) return;
        try { document.adopt_partition_layout(preview,excluded);dialog.accept(); }
        catch(const std::exception& error){warn(&dialog,error);}
    });
    refresh();
    return dialog.exec()==QDialog::Accepted;
}

void export_partitions_dialog(QWidget* parent,const Document& document) {
    if (document.partitions().empty()) return;
    QDialog dialog(parent);dialog.setWindowTitle("Export partitions");dialog.resize(455,240);
    QFormLayout form(&dialog);
    QComboBox format(&dialog);format.addItems({"RAxML-style text","NEXUS charsets","RAxML-NG"});
    QComboBox type(&dialog);type.addItems({"Nucleotide","Protein"});
    if (document.nucleotide_ids().empty()) type.setCurrentIndex(1);
    QLineEdit protein("LG",&dialog),nucleotide("GTR",&dialog);
    QCheckBox paired("Also export a FASTA of this molecule type",&dialog);
    form.addRow("Format",&format);form.addRow("Molecule type",&type);
    form.addRow("Protein model",&protein);form.addRow("RAxML-NG nucleotide model",&nucleotide);form.addRow(&paired);
    format.setToolTip("Choose the partition format used by your phylogenetic analysis software.");
    type.setToolTip("Choose which molecule type the scheme describes and the paired FASTA contains.");
    protein.setToolTip("Enter the substitution model for RAxML-NG protein partitions, such as LG.");
    nucleotide.setToolTip("Enter the substitution model for RAxML-NG nucleotide partitions, such as GTR.");
    paired.setToolTip("Save a FASTA file whose column coordinates match the partition scheme.");
    const auto showModels=[&] {
        const auto isRaxmlNg=format.currentIndex()==static_cast<int>(PartitionFormat::RaxmlNg);
        form.setRowVisible(&protein,isRaxmlNg && type.currentIndex()==1);
        form.setRowVisible(&nucleotide,isRaxmlNg && type.currentIndex()==0);
    };
    QObject::connect(&format,&QComboBox::currentIndexChanged,&dialog,showModels);
    QObject::connect(&type,&QComboBox::currentIndexChanged,&dialog,showModels);
    showModels();
    QDialogButtonBox buttons(QDialogButtonBox::Save|QDialogButtonBox::Cancel,&dialog);form.addRow(&buttons);
    QObject::connect(&buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    QObject::connect(&buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    if (dialog.exec()!=QDialog::Accepted) return;
    try {
        const auto molecule=type.currentIndex()?RowKind::Protein:RowKind::Nucleotide;
        auto scheme=partition_scheme(document.partitions(),molecule,static_cast<PartitionFormat>(format.currentIndex()),
                                     protein.text().toStdString(),nucleotide.text().toStdString());
        const auto targetScheme=scheme_destination(parent,format.currentIndex()==1);
        if (targetScheme.isEmpty()) return;
        QString targetFasta;
        if (paired.isChecked()) {
            std::vector<SequenceId> ids;
            for (const auto& row : document.rows()) if (row.kind==molecule) ids.push_back(row.id);
            if (ids.empty()) throw std::invalid_argument("No rows have the chosen molecule type.");
            const auto path=choose_output_filename(parent,"Save concatenated FASTA","concatenated.fasta","FASTA (*.fasta *.fa)");
            if (path.isEmpty()) return;
            targetFasta=approve_output_path(parent,path,OutputFormat::Fasta,&document);
            if (targetFasta.isEmpty()) return;
            if (QFileInfo(targetScheme).absoluteFilePath()==QFileInfo(targetFasta).absoluteFilePath())
                throw std::invalid_argument("Choose different paths for the FASTA and scheme.");
            const auto subset=document.subset(ids);
            const auto error=write_output_atomic(targetFasta,[&](std::ostream& out){write_fasta(out,subset);});
            if (!error.isEmpty()) throw std::runtime_error(error.toStdString());
        }
        try { write_scheme(targetScheme,scheme); }
        catch(const std::exception& error) {
            if (targetFasta.isEmpty()) throw;
            throw std::runtime_error("FASTA exported to "+targetFasta.toStdString()+
                                     ". The partition scheme could not be saved. "+error.what());
        }
    } catch(const std::exception& error) { warn(parent,error); }
}
}
