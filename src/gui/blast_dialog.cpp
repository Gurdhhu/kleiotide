#include "gui/preview_table.hpp"
#include <QKeyEvent>
#include "gui/blast_dialog.hpp"
#include "gui/blast_widgets.hpp"
#include "core/version.hpp"
#include <QClipboard>
#include "gui/search_status.hpp"
#include "gui/app_settings.hpp"
#include "gui/blast_data.hpp"
#include "gui/file_output.hpp"
#include "gui/local_blast.hpp"
#include <QAbstractTableModel>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QDoubleValidator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPlainTextEdit>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QRegularExpression>
#include <QSaveFile>
#include <QScreen>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSortFilterProxyModel>
#include <QSpinBox>
#include <QSslSocket>
#include <QStandardPaths>
#include <QTabWidget>
#include <QTableView>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTimeZone>
#include <QTimer>
#include <QUuid>
#include <QVBoxLayout>
#include <set>
namespace kleiotide {
namespace {
// Shared across all open BLAST dialogs; one server contact per ten seconds.
qint64 nextContact = 0;
QPointer<QProcess> remoteClient;
bool confirm_submission(QWidget *parent, const QString &title,
                        const QString &message) {
  QMessageBox box(QMessageBox::Question, title, message,
                  QMessageBox::Yes | QMessageBox::No, parent);
  box.setTextFormat(Qt::PlainText);
  box.setDefaultButton(QMessageBox::No);
  return box.exec() == QMessageBox::Yes;
}

class ScientificSpin final : public QDoubleSpinBox {
public:
  using QDoubleSpinBox::QDoubleSpinBox;
  QString textFromValue(double v) const override {
    return QString::number(v, 'g', 10);
  }
  double valueFromText(const QString &s) const override { return s.toDouble(); }
  QValidator::State validate(QString &s, int &pos) const override {
    QDoubleValidator validator(1e-100, 1e6, 100);
    validator.setNotation(QDoubleValidator::ScientificNotation);
    validator.setLocale(QLocale::c());
    return validator.validate(s, pos);
  }
};
class Table final : public QAbstractTableModel {
public:
  explicit Table(const QWidget& owner):owner_(owner){}
  BlastTable rows;
  std::vector<BlastGraphic> graphics;
  static constexpr int graphicColumn=7;
  int rowCount(const QModelIndex &p = {}) const override {
    return p.isValid() ? 0 : int(rows.size());
  }
  int columnCount(const QModelIndex &p = {}) const override {
    return p.isValid() ? 0 : int(blast_columns().size())+1;
  }
  QVariant headerData(int s, Qt::Orientation o, int role) const override {
    if (o == Qt::Horizontal && role == Qt::DisplayRole)
      return s==graphicColumn?QString("Graphic summary"):blast_columns().value(s-(s>graphicColumn));
    return {};
  }
  QVariant data(const QModelIndex &i, int role) const override {
    if (!i.isValid())
      return {};
    if(i.column()==graphicColumn) {
      const auto& graphic=graphics[i.row()];
      if(role==BlastGraphicDelegate::role)return QVariant::fromValue(graphic);
      if(role==Qt::ToolTipRole)return BlastGraphicDelegate::description(graphic);
      if(role!=Qt::UserRole)return {};
    }
    const int c=i.column()-(i.column()>graphicColumn);
    if (role == Qt::DisplayRole || role == Qt::ToolTipRole)
      return rows[i.row()][c];
    if (role == Qt::ForegroundRole && i.column() == 4)
      return owner_.palette().color(QPalette::Base).lightness()<128?
          owner_.palette().color(QPalette::Link):QColor("#1466bc");
    if (role == Qt::UserRole) {

      if (blast_numeric_column(c))
        return rows[i.row()][c].toDouble();
      return rows[i.row()][c];
    }
    return {};
  }
  void replace(BlastTable values, std::vector<BlastGraphic> spans = {}) {
    beginResetModel();
    graphics=std::move(spans);
    rows = std::move(values);
    endResetModel();
  }
private:
  const QWidget& owner_;
};
class HistoryItem final : public QTableWidgetItem {
public:
  using QTableWidgetItem::QTableWidgetItem;
  bool operator<(const QTableWidgetItem& other) const override {
    if(column()==4)return data(Qt::UserRole).toLongLong()<other.data(Qt::UserRole).toLongLong();
    if(column()==0)return data(Qt::UserRole+2).toDateTime()<other.data(Qt::UserRole+2).toDateTime();
    return QTableWidgetItem::operator<(other);
  }
};

class Dialog final : public QDialog {
public:
  BlastServices services;
  std::shared_ptr<Document> source;
  std::vector<SequenceId> selected;
  bool protein;
  BlastOptions options;
  std::vector<BlastQuery> queries;
  std::vector<std::vector<BlastQuery>> batches;
  std::vector<BlastHit> hits;
  QJsonArray completed;
  QJsonObject metadataCache;
  std::size_t batch = 0, resultBytes = 0;
  QString rid, jobPath, searchTime, finishedAt;
  QStringList pendingJobs;
  bool confirming=false;
  QTableWidget* history;
  QPlainTextEdit* jobDetails;
  QPushButton *stop,*retrieve,*clearHistory,*deleteJob,*openJob;
  inline static QHash<QString,Dialog*> activeJobs;
  inline static quint64 historyRevision=0;
  quint64 displayedRevision=0;
  QStringList accessions;
  bool running = false, metadata = false;
  int generation = 0, processGeneration = 0;
  QTimer timer, heartbeat;
  qint64 waitUntil = 0, monitorStarted = 0, phaseStarted = 0;
  int polls = 0, readyRetries = 0, emptyReplies = 0;
  bool checkingVersion = false, clientVersionChecked = false;
  QString phase, lastServer;
  QJsonArray diagnostics;
  QPlainTextEdit *details;
  QNetworkAccessManager network;
  QNetworkReply *reply = nullptr;
  QProcess process;
  std::unique_ptr<QTemporaryDir> temp;
  Table model;
  QTableView *table;
  QTabWidget *tabs;
  QSortFilterProxyModel proxy;
  QLabel *status, *summary, *badge;
  QPushButton *start, *resume, *cancel, *saveTable, *fetch, *saveJob,
      *saveReport, *openRid;
  QComboBox *scope, *database, *task, *strand, *matrix;
  QLineEdit *email, *entrez, *launcher;
  QSpinBox *maxHits, *word, *reward, *penalty, *gapOpen, *gapExtend,
      *composition, *waitMinutes;
  QDoubleSpinBox *expect, *identity, *coverage;
  QCheckBox *exclude, *mask, *soft, *shortQuery, *useToolkit;
  QWidget *controls;
  Dialog(std::shared_ptr<Document> d, std::vector<SequenceId> ids, bool p,
         QWidget *parent, BlastServices service)
      : QDialog(parent), services(std::move(service)), source(std::move(d)),
        selected(std::move(ids)), protein(p),model(*this) {
    if (services.search.host() != "127.0.0.1" &&
        services.search.host() != "localhost") {
      services.contactMs = std::max(10000, services.contactMs);
      services.pollMs = std::max(60000, services.pollMs);
    }
    setObjectName("blastDialog");
    setWindowFlags(windowFlags() | Qt::WindowMinMaxButtonsHint | Qt::WindowCloseButtonHint);
    setWindowModality(Qt::WindowModal);
    setWindowTitle(p ? "NCBI protein BLAST" : "NCBI nucleotide BLAST");
    resize(680, 620);
    auto *outer = new QVBoxLayout(this);
    auto *bodyScroll = new QScrollArea;
    bodyScroll->setWidgetResizable(true);
    auto *body = new QWidget;
    bodyScroll->setWidget(body);
    tabs = new QTabWidget;
    tabs->addTab(bodyScroll, "Search options");
    outer->addWidget(tabs, 1);
    auto *resultPage = new QWidget;
    auto *resultsLayout = new QVBoxLayout(resultPage);
    tabs->addTab(resultPage, "Results");
    auto *layout = new QVBoxLayout(body);
    auto *notice =
        new QLabel("Searches NCBI over HTTPS. Query sequences are sent to "
                   "NCBI; original names and traces stay on this computer. Queries use a snapshot taken when this window opens.");
    notice->setWordWrap(true);
    layout->addWidget(notice);
    controls = new QWidget;
    auto *controlLayout = new QVBoxLayout(controls);
    controlLayout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(controls);
    auto section = [&](const QString &title) {
      auto *group = new QGroupBox(title);
      auto *f = new QFormLayout(group);
      f->setFieldGrowthPolicy(QFormLayout::FieldsStayAtSizeHint);
      f->setRowWrapPolicy(QFormLayout::WrapLongRows);
      controlLayout->addWidget(group);
      return f;
    };
    auto *form = section("Query and destination");
    auto combo = [&](const char *id, const QString &label,
                     const QStringList &list) {
      auto *c = new QComboBox;
      c->setObjectName(id);
      c->addItems(list);
      c->setSizeAdjustPolicy(QComboBox::AdjustToContents);
      form->addRow(label, c);
      return c;
    };
    auto spin = [&](const char *id, const QString &label, int low, int high,
                    int value) {
      auto *w = new QSpinBox;
      w->setObjectName(id);
      w->setRange(low, high);
      w->setValue(value);
      w->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
      form->addRow(label, w);
      return w;
    };
    auto real = [&](const char *id, const QString &label, double low,
                    double high, double value, int decimals) {
      QDoubleSpinBox *w =
          QString::fromLatin1(id) == "blastExpect"
              ? static_cast<QDoubleSpinBox *>(new ScientificSpin)
              : new QDoubleSpinBox;
      w->setObjectName(id);
      w->setDecimals(decimals);
      w->setRange(low, high);
      w->setValue(value);
      w->setMaximumWidth(
          fontMetrics().horizontalAdvance("0.000000000000e-100") + 40);
      form->addRow(label, w);
      return w;
    };
    scope = combo("blastScope", "Query scope",
                  {"Selected names", "All nucleotide sequences"});
    scope->setCurrentIndex(selected.empty() ? 1 : 0);
    database = combo("blastDatabase", "NCBI database", blast_databases(p));
    task =
        combo("blastTask", "Search strategy",
              p ? QStringList{"blastp"} : QStringList{"megablast", "blastn"});
    email = new QLineEdit;
    email->setObjectName("blastEmail");
    email->setMinimumWidth(240);
    email->setPlaceholderText("Set a default in Settings → BLAST");
    form->addRow("NCBI contact email *", email);
    form = section("Targets and result filters");
    maxHits = spin("blastMaxHits", "Maximum target sequences", 1, 5000, 10);
    expect = real("blastExpect", "E-value threshold", 1e-100, 1e6, .05, 100);
    identity = real("blastIdentity", "Minimum identity (%)", 0, 100, 0, 2);
    coverage = real("blastCoverage", "Minimum query cover (%)", 0, 100, 0, 2);
    form = section("Scoring and masking");
    auto* advanced=advanced_blast(form->parentWidget());
    controlLayout->insertWidget(controlLayout->count()-1,advanced);
    word = spin("blastWord", "Word size", 2, 256, p ? 3 : 28);
    reward = spin("blastReward", "Match reward", 1, 5, 1);
    penalty = spin("blastPenalty", "Mismatch penalty", -10, -1, -2);
    form->setRowVisible(reward, !p);
    form->setRowVisible(penalty, !p);
    gapOpen = spin("blastGapOpen", "Gap open (both 0 = default)", 0, 100, 0);
    gapExtend = spin("blastGapExtend", "Gap extension", 0, 100, 0);
    matrix = combo("blastMatrix", "Scoring matrix",
                   {"BLOSUM62", "BLOSUM45", "BLOSUM50", "BLOSUM80", "BLOSUM90",
                    "PAM250", "PAM30", "PAM70"});
    composition = spin("blastComposition", "Composition statistics", 0, 3, 2);
    form->setRowVisible(matrix, p);
    form->setRowVisible(composition, p);

    mask = new QCheckBox(p ? "Low-complexity filtering (SEG)"
                           : "Low-complexity filtering (DUST)");
    soft = new QCheckBox("Mask during seed lookup only");
    soft->setChecked(true);
    shortQuery = new QCheckBox("Automatically adjust short queries");
    form->addRow(mask);
    form->addRow(soft);
    form->addRow(shortQuery);
    form = section("Monitoring");
    waitMinutes = spin("blastWaitMinutes",
                       "Maximum monitoring time per batch (min)", 1, 1440, 120);
    connect(task, &QComboBox::currentTextChanged, this,
            [this](const QString &t) {
              word->setValue(protein ? 3 : t == "megablast" ? 28 : 11);
              reward->setValue(t == "blastn" ? 2 : 1);
              penalty->setValue(t == "blastn" ? -3 : -2);
              gapOpen->setValue(0);
              gapExtend->setValue(0);
            });
    const auto &defaults = AppSettings::instance().values();
    database->setCurrentText(p ? defaults.blastProteinDatabase
                               : defaults.blastNucleotideDatabase);
    task->setCurrentText(p ? "blastp"
                         : defaults.blastNucleotideTask == "blastn"
                             ? "blastn"
                             : "megablast");
    email->setText(defaults.blastEmail);
    maxHits->setValue(defaults.blastMaxHits);
    expect->setValue(defaults.blastExpect);
    identity->setValue(defaults.blastIdentity);
    coverage->setValue(defaults.blastCoverage);
    mask->setChecked(p ? defaults.blastProteinMask
                       : defaults.blastNucleotideMask);
    waitMinutes->setValue(defaults.blastWaitMinutes);
    const std::vector<std::pair<QWidget *, QString>> help = {
        {scope, "Search selected nucleotide names or all nucleotide sequences."},
        {database, "Choose an NCBI database."},
        {task, "Megablast finds close matches; blastn is more sensitive."},
        {email, "Required contact address for NCBI requests."},
        {maxHits, "Maximum targets retrieved before result filters."},
        {expect, "Smaller values require stronger matches."},
        {identity, "Minimum identity of the best-scoring HSP."},
        {coverage, "Minimum query coverage across all HSPs."},
        {word, "Larger seed words are faster and less sensitive."},
        {reward, "Score for matching nucleotide bases."},
        {penalty, "Score for mismatching nucleotide bases."},
        {gapOpen, "Cost to open a gap; both 0 uses the task default."},
        {gapExtend, "Cost for each additional gap residue."},
        {matrix, "Protein substitution scoring matrix."},
        {composition,
         "0: off; 1: traditional; 2: conditional; 3: unconditional."},
        {mask, "Mask simple repetitive regions."},
        {soft, "Allow alignment extension through masked regions."},
        {shortQuery, "Let NCBI adjust settings for very short queries."},
        {waitMinutes,
         "Stop monitoring at this limit; keep the RID for Resume."}};
    for (const auto &[widget, tip] : help)
      widget->setToolTip(tip);
    controlLayout->addStretch();
    auto refilter = [this] {
      if (running || hits.empty())
        return;
      options.identity = identity->value();
      options.coverage = coverage->value();
      options.expect = expect->value();
      refresh();
    };
    connect(identity, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [refilter](double) { refilter(); });
    connect(coverage, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [refilter](double) { refilter(); });
    connect(expect, qOverload<double>(&QDoubleSpinBox::valueChanged), this,
            [refilter](double) { refilter(); });
    summary =
        new QLabel("Identity and query-cover filters are applied to received "
                   "hits. Retrieving 10 targets can show fewer than 10 after "
                   "filtering. Query cover = union of all HSP query spans; "
                   "other metrics = best bit-score HSP. Sequence release date is "
                   "the GenBank creation date; authors come from the direct submission, when available.");
    summary->setToolTip(summary->text());
    summary->setText("Cover = union of HSP query spans; other metrics use the "
                     "best HSP. Filters apply locally.");
    summary->setWordWrap(true);
    resultsLayout->addWidget(summary);
    proxy.setSourceModel(&model);
    proxy.setSortRole(Qt::UserRole);
    table = new QTableView;
    table->setObjectName("blastResults");
    table->setModel(&proxy);
    table->setSortingEnabled(true);
    table->sortByColumn(-1, Qt::AscendingOrder);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Interactive);
    table->setItemDelegateForColumn(Table::graphicColumn,new BlastGraphicDelegate(table));
    size_blast_columns(table,false);
    resultsLayout->addWidget(table, 1);
    connect(
        table, &QTableView::clicked, this, [this](const QModelIndex &index) {
          if (index.column() == 4) {
            const auto accession = index.data().toString();
            QDesktopServices::openUrl(
                QUrl("https://www.ncbi.nlm.nih.gov/" +
                     QString(protein ? "protein/" : "nuccore/") +
                     QString::fromLatin1(QUrl::toPercentEncoding(accession))));
          }
        });
    status = new QLabel("Configure a search. Nothing has been submitted.");
    status->setObjectName("blastStatus");
    status->setTextFormat(Qt::PlainText);
    status->setWordWrap(true);
    badge=new QLabel;badge->setObjectName("blastStatusBadge");search_status(badge,"Ready — no search submitted","#e7effa");resultsLayout->insertWidget(0,badge);
    resultsLayout->addWidget(status);
    details = new QPlainTextEdit;
    details->setObjectName("blastDiagnostics");
    details->setReadOnly(true);
    details->setMaximumBlockCount(400);
    details->setMaximumHeight(120);
    details->setPlaceholderText(
        "Timestamped request and client diagnostics appear here. No network "
        "contact occurs until submission confirmation.");
    resultsLayout->addWidget(details);
    auto *buttons = new QDialogButtonBox;
    add_history_tab();
    auto *actions = new QHBoxLayout;
    outer->addLayout(actions);
    auto *openWeb = new QPushButton("Open NCBI BLAST and copy query");
    openWeb->setObjectName("blastOpenWeb");
    openWeb->setToolTip("Copy ungapped FASTA with original names and duplicate sequences. Paste it into the NCBI nucleotide BLAST page to search in your browser.");
    actions->addWidget(openWeb);
    actions->addStretch();

    connect(openWeb, &QPushButton::clicked, this, [this] {
      const auto fasta = blast_web_fasta(*source, query_ids());
      if (fasta.isEmpty()) {
        QMessageBox::warning(this, "Open NCBI BLAST", "There are no nonempty nucleotide sequences in the query scope.");
        return;
      }
      QApplication::clipboard()->setText(fasta);
      if (!QDesktopServices::openUrl(QUrl("https://blast.ncbi.nlm.nih.gov/Blast.cgi?PAGE_TYPE=BlastSearch")))
        QMessageBox::information(this, "Open NCBI BLAST", "The FASTA query was copied. Open NCBI nucleotide BLAST in your browser and paste it into the query box.");
    });
    start = new QPushButton("Search NCBI");
    start->setObjectName("blastStart");
    saveJob =
        buttons->addButton("Save job copy…", QDialogButtonBox::ActionRole);
    fetch = buttons->addButton("Fetch GenBank metadata",
                               QDialogButtonBox::ActionRole);
    fetch->setObjectName("blastMetadata");
    saveTable = new QPushButton("Save table…");
    saveTable->setObjectName("blastSaveTable");
    cancel = new QPushButton("Close");
    cancel->setObjectName("blastCancel");
    actions->addWidget(start);
    actions->addWidget(saveTable);
    actions->addWidget(cancel);
    saveTable->setVisible(tabs->currentIndex()==1);
    connect(tabs,&QTabWidget::currentChanged,this,[this](int index){saveTable->setVisible(index==1);});
    fetch->setEnabled(false);
    saveTable->setEnabled(false);
    saveJob->setEnabled(false);
    saveReport = buttons->addButton("Save diagnostic report…",
                                    QDialogButtonBox::ActionRole);
    saveReport->setObjectName("blastSaveReport");
    openRid =
        buttons->addButton("Open RID at NCBI", QDialogButtonBox::ActionRole);
    openRid->setObjectName("blastOpenRid");
    openRid->setEnabled(false);
    auto *recordsRow = new QWidget;auto* recordsGrid=new QGridLayout(recordsRow);recordsGrid->setContentsMargins(0,0,0,0);int recordIndex=0;
    for (auto *button : {fetch, saveJob, saveReport, openRid}) {
      buttons->removeButton(button);
      recordsGrid->addWidget(button,recordIndex/2,recordIndex%2);++recordIndex;
    }
    resultsLayout->addWidget(recordsRow);
    if (auto *screen = this->screen()) {
      const auto size = screen->availableGeometry().size();
      resize(std::min(680, std::max(360, size.width() - 48)),
             std::min(620, std::max(360, size.height() - 64)));
    }
    connect(start, &QPushButton::clicked, this, [this] { begin(); });
    connect(cancel, &QPushButton::clicked, this, &Dialog::reject);
    connect(saveTable, &QPushButton::clicked, this, [this] { export_table(); });
    connect(fetch, &QPushButton::clicked, this, [this] { begin_metadata(); });
    connect(saveJob, &QPushButton::clicked, this, [this] {
      const auto path =
          choose_export_path(this, "Save BLAST job copy", {}, "JSON (*.json)",
                             OutputFormat::Table, source.get());
      if (!path.isEmpty()) {
        auto before = jobPath;
        jobPath = path;
        persist();
        jobPath = before;
      }
    });
    start->setToolTip("Validate options, then review and confirm the queries "
                      "before sending anything to NCBI.");
    saveJob->setToolTip("Save query data, options, completed hits and any "
                        "current RID so this search can be resumed. This file "
                        "contains sequences and original names.");
    fetch->setToolTip(
        "Retry missing GenBank record details without repeating BLAST.");
    saveTable->setToolTip("Save search settings and filtered hits as XLSX, TSV or CSV.");
    cancel->setToolTip(
        "While running, stop monitoring or stop the external client, retaining "
        "completed results. Submitted sequences cannot be retracted. When "
        "idle, close the dialog.");
    saveReport->setToolTip(
        "Save timestamps, elapsed time, RID, backend parameters and client "
        "diagnostics to help investigate delays or failures. Query sequences "
        "are omitted.");
    openRid->setToolTip(
        "Open the current Request ID on NCBI's website to check the same "
        "server job; this does not submit a new query.");
    connect(openRid, &QPushButton::clicked, this, [this] {
      QUrl url(services.search);
      QUrlQuery q;
      q.addQueryItem("CMD", "Get");
      q.addQueryItem("RID", rid);
      q.addQueryItem("PROGRAM", protein ? "blastp" : "blastn");
      url.setQuery(q);
      QDesktopServices::openUrl(url);
    });
    connect(saveReport, &QPushButton::clicked, this, [this] {
      auto path = choose_output_filename(this, "Save BLAST diagnostic report",
                                         {}, "Text (*.txt)", nullptr,
                                         QFileDialog::DontConfirmOverwrite);
      if (path.isEmpty())
        return;
      if (QFileInfo(path).suffix().isEmpty())
        path += ".txt";
      path = approve_output_path(this, path, OutputFormat::Table, source.get());
      if (path.isEmpty())
        return;
      QString text =
          "Kleiotide " + QString::fromLatin1(version) + " BLAST diagnostics\nDatabase: " + options.database +
          "; task: " + options.task + "; backend: " +
          (options.toolkit() ? options.launcher : QString("Built-in HTTPS")) +
          "\nCurrent status: " + status->text() + "\n" +
          details->toPlainText() + "\n";
      auto error = write_export_atomic(
          path, OutputFormat::Table, source.get(), [&](auto &out) {
            const auto bytes = text.toUtf8();
            out.write(bytes.constData(), bytes.size());
          });
      if (!error.isEmpty())
        QMessageBox::warning(this, "Diagnostic report", error);
    });
    heartbeat.setInterval(1000);
    connect(&heartbeat, &QTimer::timeout, this, [this] {
      if(displayedRevision!=historyRevision)refresh_history();
      else tick_history();
      if (!running)
        return;
      const auto now = QDateTime::currentMSecsSinceEpoch();
      if (checkingVersion && now - phaseStarted >= 10000) {
        fail("BLAST+ did not respond to -version-full within 10 seconds. "
             "Verify the configured executable.");
        return;
      }
      if (!metadata && monitorStarted &&
          now - monitorStarted >= ((services.search.host() == "127.0.0.1" ||
                                    services.search.host() == "localhost") &&
                                           services.testTimeoutMs > 0
                                       ? services.testTimeoutMs
                                       : qint64(options.waitMinutes) * 60000)) {
        fail("Monitoring time limit reached. NCBI may still be searching. "
             "Resume reuses the saved RID.");
        return;
      }
      update_status();
    });
    heartbeat.start();
    timer.setSingleShot(true);
    connect(&timer, &QTimer::timeout, this, [this] { next(); });
  }
  ~Dialog() override {
    if(activeJobs.value(jobPath)==this){
      activeJobs.remove(jobPath);
      ++historyRevision;
    }
    running = false;
    ++generation;
    timer.stop();
    if (reply) {
      reply->disconnect(this);
      reply->abort();
      reply = nullptr;
    }
    process.disconnect(this);
    if (process.state() != QProcess::NotRunning) {
      process.kill();
      process.waitForFinished(1000);
    }
  }
  QByteArray processBytes, log;
  BlastOptions read() const {
    BlastOptions o;
    o.protein = protein;
    o.waitMinutes = waitMinutes->value();
    o.database = database->currentText();
    o.task = task->currentText();
    o.email = email->text().trimmed();
    o.maxHits = maxHits->value();
    o.expect = expect->value();
    o.identity = identity->value();
    o.coverage = coverage->value();
    o.word = word->value();
    o.reward = reward->value();
    o.penalty = penalty->value();
    o.gapOpen = gapOpen->value();
    o.gapExtend = gapExtend->value();
    o.matrix = matrix->currentText();
    o.composition = composition->value();
    o.mask = mask->isChecked();
    o.softMask = soft->isChecked();
    o.shortQuery = shortQuery->isChecked();
    return o;
  }
  void set_running(bool on) {
    running = on;
    if(on)search_status(badge,metadata?"Fetching GenBank metadata":"Search in progress","#d7eaff");
    if (on)
      tabs->setCurrentIndex(1);
    else
      waitUntil = 0;
    saveJob->setEnabled(!queries.empty());
    controls->setEnabled(!on);
    start->setEnabled(!on);
    if(on)activeJobs.insert(jobPath,this);
    else if(activeJobs.value(jobPath)==this)activeJobs.remove(jobPath);
    ++historyRevision;
    history_controls();
    if(!on)QTimer::singleShot(0,this,[this]{refresh_history();resume_next();});
    fetch->setEnabled(!on && !hits.empty());
    saveTable->setEnabled(!on && !queries.empty());
    cancel->setText(on ? "Stop monitoring" : "Close");
  }
  void reject() override {
    pendingJobs.clear();
    if (running) {
      ++generation;
      timer.stop();
      running = false;
      if (reply) {
        reply->abort();
        reply = nullptr;
      }
      if (process.state() != QProcess::NotRunning) {
        process.kill();
        process.waitForFinished(1000);
      }
      record("Monitoring stopped. Submitted remote queries cannot be retracted.");
      persist();
      set_running(false);
      search_status(badge,"Cancelled monitoring — completed results retained","#eeeeee");
      status->setText(
          "Monitoring stopped. To continue, select this job under Recent BLAST searches.");
      return;
    }
    QDialog::reject();
  }
  void fail(const QString &error) {
    timer.stop();
    ++generation;
    set_running(false);
    checkingVersion = false;
    if (reply) {
      reply->abort();
      reply = nullptr;
    }
    if (process.state() != QProcess::NotRunning) {
      process.kill();
      process.waitForFinished(1000);
    }
    record("Stopped: " + error);
    set_running(false);
    persist();
    search_status(badge,metadata?"Metadata failed — BLAST hits retained":"Failed — completed results retained","#ffd9dc");
    status->setText(error.simplified().left(360) +
                    "\nCompleted results are retained. Job: " + QFileInfo(jobPath).fileName());
  }
  void refresh() {
    try {
      std::vector<BlastGraphic> graphics;
      auto rows=blast_table(queries,hits,options,&graphics);
      model.replace(std::move(rows),std::move(graphics));
    } catch (const std::exception &e) {
      status->setText(e.what());
    }
    saveTable->setEnabled(!running && !queries.empty());
  }
  QJsonObject state() const {
    QJsonArray qs;
    for (const auto &q : queries) {
      QJsonArray names, numbers;
      for (const auto &name : q.names)
        names.append(name);
      for (auto n : q.numbers)
        numbers.append(n);
      qs.append(QJsonObject{{"id", q.id},
                            {"sequence", q.sequence},
                            {"names", names},
                            {"numbers", numbers}});
    }
    return {{"format", "Kleiotide BLAST job"},
            {"version", 1},
            {"options", options.json()},
            {"searchStarted",searchTime},
            {"finishedAt",finishedAt},
            {"batchCount",int(batches.size())},
            {"lastServer",lastServer},
            {"queries", qs},
            {"batch", int(batch)},
            {"rid", rid},
            {"completed", completed},
            {"metadataSchema",2},{"metadata", metadataCache},
            {"diagnostics", diagnostics}};
  }
  bool persist() {
    if (jobPath.isEmpty())
      return true;
    const auto error = write_output_atomic(jobPath, [&](auto &out) {
      const auto bytes = QJsonDocument(state()).toJson();
      if (bytes.size() > 128 * 1024 * 1024)
        throw std::length_error("Job file exceeds 128 MiB");
      out.write(bytes.constData(), bytes.size());
    });
    if (!error.isEmpty()) {
      status->setText("Could not save resumable job: " + error);
      return false;
    }
    return true;
  }
  std::vector<SequenceId> query_ids() const {
    if (scope->currentIndex() != 1) return selected;
    std::vector<SequenceId> ids;
    ids.reserve(source->rows().size());
    for (const auto &row : source->rows()) ids.push_back(row.id);
    return ids;
  }

  void begin() {
    const auto previousOptions = options;
    const auto previousQueries = queries;
    const auto previousBatches = batches;
    bool committed = false;
    try {
      options = read();
      if (auto e = options.error(); !e.isEmpty()) {
        QMessageBox::warning(this, "BLAST options", e);
        options = previousOptions;
        return;
      }
      queries = blast_queries(*source, query_ids(), protein);
      if (queries.empty()) {
        QMessageBox::warning(
            this, "BLAST query scope",
            "No nonempty sequences of the requested molecule in this scope.");
        options = previousOptions;
        queries = previousQueries;
        return;
      }
      std::size_t residues = 0, names = 0;
      for (const auto &q : queries) {
        residues += q.sequence.size();
        names += q.names.size();
      }
      if (residues > 20000000 || queries.size() > 20000)
        throw std::length_error("Public-server job exceeds 20 million residues "
                                "or 20,000 unique queries. Use local BLAST+.");
      batches = blast_batches(queries);
      const auto message =
          QString("Send %1 sequences (%2 unique queries, %3 residues) in %4 "
                  "batches to NCBI?\nDatabase: %5; task: %6; max targets: %7; "
                  "E value: %8\nBackend: %9\nBatching respects shared-server "
                  "limits; large jobs may take hours. Query names stay local. "
                  "A local resumable job stores query data.")
              .arg(names)
              .arg(queries.size())
              .arg(residues)
              .arg(batches.size())
              .arg(options.database, options.task)
              .arg(options.maxHits)
              .arg(options.expect)
              .arg(options.toolkit()
                       ? "NCBI BLAST+ -remote: " + options.launcher
                       : QString("Built-in HTTPS"));
      if (!confirm_submission(this, "Submit BLAST queries?", message)) {
        options = previousOptions;
        queries = previousQueries;
        batches = previousBatches;
        return;
      }
      committed = true;
      diagnostics = {};
      details->clear();
      monitorStarted = 0;
      clientVersionChecked = false;
      checkingVersion = false;
      polls = 0;
      readyRetries = 0;
      emptyReplies = 0;
      record("Confirmed " + options.task + " / " + options.database +
             "; backend " +
             (options.toolkit() ? options.launcher : QString("HTTPS")));
      hits.clear();
      finishedAt.clear();
      searchTime=QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
      completed = {};
      metadataCache = {};
      batch = 0;
      resultBytes = 0;
      rid.clear();
      metadata = false;
      model.replace({});
      lastServer.clear();
      jobPath.clear();
      const auto root = job_root();
      if (!QDir().mkpath(root))
        throw std::runtime_error("Cannot create job storage");
      jobPath =
          root + '/' + QUuid::createUuid().toString(QUuid::Id128) + ".json";
      if (!persist()) {
        QMessageBox::warning(this, "BLAST job storage", status->text());
        return;
      }
      AppSettings::instance().remember_if_empty(&AppPreferences::blastEmail, options.email);
      set_running(true);
      ++generation;
      schedule(0);
    } catch (const std::exception &e) {
      if (!committed) {
        options = previousOptions;
        queries = previousQueries;
        batches = previousBatches;
        QMessageBox::warning(this, "BLAST search", QString::fromUtf8(e.what()));
        return;
      }
      fail(e.what());
    }
  }
  void record(const QString &text) {
    if (text.isEmpty())
      return;
    const auto line = QDateTime::currentDateTimeUtc().toString(Qt::ISODate) +
                      "  " + text.left(8192);
    diagnostics.append(line);
    while (diagnostics.size() > 400)
      diagnostics.removeFirst();
    details->appendPlainText(line);
  }
  void record_response(const QByteArray &bytes) {
    const auto prefix = bytes.left(512).trimmed();
    if (prefix.startsWith('<') || prefix.toLower().contains("<html"))
      record("NCBI returned an HTML page (" + QString::number(bytes.size()) + " bytes).");
    else if (!prefix.isEmpty())
      record("NCBI returned an unexpected text reply (" + QString::number(bytes.size()) + " bytes).");
  }
  void set_phase(const QString &value) {
    phase = value;
    search_status(badge,metadata?"Fetching GenBank metadata":"Search in progress",metadata?"#fff0c2":"#d7eaff");
    phaseStarted = QDateTime::currentMSecsSinceEpoch();
    waitUntil = 0;
    record(value);
    update_status();
  }
  void update_status() {
    if (!running)
      return;
    const auto now = QDateTime::currentMSecsSinceEpoch();
    QString text = phase;
    qint64 submitted=0;for(const auto& item:diagnostics){auto line=item.toString();if(line.contains("RID accepted at")&&line.contains(rid)&&!rid.isEmpty()){submitted=QDateTime::fromString(line.left(20),Qt::ISODate).toMSecsSinceEpoch();break;}}const auto elapsed=submitted?(now-submitted)/1000:monitorStarted?(now-monitorStarted)/1000:0;

    if (waitUntil > now)
      text += QString(" Next contact in %1 s (rate-limited).")
                  .arg((waitUntil - now + 999) / 1000);
    if (metadata)
      text += QString(" Metadata records remaining: %1; all %2 search batches "
                      "completed.")
                  .arg(accessions.size())
                  .arg(batches.size());
    else
      text += QString(" Batch %1/%2; elapsed %3 min %4 s; completed %5.")
                  .arg(std::min(batch + 1, batches.size()))
                  .arg(batches.size())
                  .arg(elapsed / 60)
                  .arg(elapsed % 60)
                  .arg(batch);
    if(elapsed>=600&&!rid.isEmpty())text+=" NCBI is still reporting this RID as pending. Resume keeps the same request; elapsed time includes earlier monitoring.";
    if (!lastServer.isEmpty())
      text += " Last server reply: " + lastServer;
    if (!rid.isEmpty())
      text += " · RID " + rid;

    text += "\nJob: " + jobPath;
    status->setText(text);
    openRid->setEnabled(!rid.isEmpty());
  }
  void schedule(int minimumMs) {
    const auto now = QDateTime::currentMSecsSinceEpoch();
    const auto at = std::max(now + minimumMs, nextContact);
    nextContact = at + services.contactMs;
    waitUntil = at;
    phase = metadata ? "Waiting to fetch GenBank metadata."
            : rid.isEmpty()
                ? "Waiting to submit the next batch."
                : "NCBI search is pending; checking the saved RID at most once "
                  "a minute (not a completion estimate).";
    update_status();
    timer.start(int(std::min<qint64>(at - now, 3600000)));
  }
  void request(QUrl url, const QByteArray &post,
               const std::function<void(QByteArray)> &done) {
    if (url.scheme() == "https" && !QSslSocket::supportsSsl()) {
      fail("No TLS backend is available. Reinstall with the Qt TLS plugins "
           "(Windows Schannel) deployed beside the application.");
      return;
    }
    set_phase(metadata         ? "Downloading GenBank metadata…"
              : post.isEmpty() ? "Checking NCBI / downloading a result…"
                               : "Submitting query batch to NCBI…");
    const auto current = generation;
    QNetworkRequest req(url);
    req.setHeader(QNetworkRequest::UserAgentHeader, "Kleiotide/" + QString::fromLatin1(version));
    req.setTransferTimeout(120000);
    if (!post.isEmpty())
      req.setHeader(QNetworkRequest::ContentTypeHeader,
                    "application/x-www-form-urlencoded");
    reply = post.isEmpty() ? network.get(req) : network.post(req, post);
    auto *active = reply;
    auto bytes = std::make_shared<QByteArray>();
    connect(active, &QNetworkReply::readyRead, this, [this, active, bytes] {
      *bytes += active->readAll();
      if (bytes->size() > 64 * 1024 * 1024)
        active->abort();
    });
    connect(active, &QNetworkReply::finished, this,
            [this, active, bytes, current, done] {
              *bytes += active->readAll();
              if (reply == active)
                reply = nullptr;
              const auto error = active->error();
              const auto errorText = active->errorString();
              active->deleteLater();
              if (!running || current != generation)
                return;
              if (error != QNetworkReply::NoError) {
                fail("Network failure (no automatic resubmission): " +
                     errorText);
                return;
              }
              if (bytes->size() > 64 * 1024 * 1024) {
                fail("Response exceeds 64 MiB");
                return;
              }
              record(QString("HTTP reply: %1 bytes").arg(bytes->size()));
              done(*bytes);
            });
  }
  void next() {
    if (!running)
      return;
    if (metadata) {
      metadata_next();
      return;
    }
    if (batch >= batches.size()) {
      set_running(false);
      refresh();
      status->setText(
          QString("Search complete: %1 hit rows. Fetching GenBank metadata…")
              .arg(model.rows.size()));
      if (!hits.empty())
        begin_metadata();
      else {
        search_status(badge,"Completed — no hits","#d9f2dc");
        status->setText("Search complete: no hits returned. Job: " + jobPath);
      }
      return;
    }
    if (batches.size() > 50 && rid.isEmpty() &&
        services.search.host() != "127.0.0.1" &&
        services.search.host() != "localhost") {
      const QTimeZone zone("America/New_York");
      if (!zone.isValid()) {
        fail("Cannot determine NCBI off-peak time; reduce to 50 batches or use "
             "local BLAST+.");
        return;
      }
      const auto eastern = QDateTime::currentDateTimeUtc().toTimeZone(zone);
      if (eastern.date().dayOfWeek() <= 5 && eastern.time().hour() >= 5 &&
          eastern.time().hour() < 21) {
        phase = "Waiting for NCBI off-peak window (weekends or 21:00–05:00 US "
                "Eastern). Cancel permits resuming later.";
        waitUntil = QDateTime::currentMSecsSinceEpoch() + 60000;
        update_status();
        timer.start(60000);
        return;
      }
    }
    if (!monitorStarted)
      monitorStarted = QDateTime::currentMSecsSinceEpoch();
    if (rid.isEmpty()) {
      QByteArray body;
      try {
        body = blast_parameters(options, batches[batch])
                   .toString(QUrl::FullyEncoded)
                   .replace("+", "%2B")
                   .toUtf8();
      } catch (const std::exception &e) {
        fail(e.what());
        return;
      }
      request(services.search, body, [this](const QByteArray &response) {
        const auto received = blast_response_field(response, "RID");
        if (received.isEmpty() || received.compare("RTOE", Qt::CaseInsensitive) == 0) {
          record_response(response);
          fail("NCBI did not return a request ID. Check the search settings, or use Open NCBI BLAST and copy query to submit it in your browser.");
          return;
        }
        rid = received;
        lastServer = "RID accepted at " +
                     QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
        record(lastServer + "; RID " + rid);
        if (!persist()) {
          set_running(false);
          status->setText("Could not save RID " + rid +
                          ". Use Save job copy before closing.");
          return;
        }
        schedule(services.pollMs);
      });
    } else {
      QUrl url(services.search);
      QUrlQuery q;
      q.addQueryItem("CMD", "Get");
      q.addQueryItem("RID", rid);

      q.addQueryItem("FORMAT_TYPE", "JSON2_S");
      q.addQueryItem("tool", "Kleiotide");
      q.addQueryItem("email", options.email);
      url.setQuery(q.toString(QUrl::FullyEncoded).replace("+", "%2B"));
      request(url, {}, [this](const QByteArray &response) {
        const auto text = QString::fromUtf8(response);
        if (text.trimmed().isEmpty()) {
          record(
              "Empty NCBI reply; retrying the same RID without resubmission.");
          if (++emptyReplies > 3) {
            fail("NCBI repeatedly returned an empty response for RID " + rid);
            return;
          }
          schedule(services.pollMs);
          return;
        }
        emptyReplies = 0;
        const auto state = blast_response_field(response, "Status").toUpper();
        if (state == "WAITING" || state == "FAILED" || state == "UNKNOWN" || state == "READY") {
          ++polls;
          lastServer = state + " at " +
                       QDateTime::currentDateTimeUtc().toString(Qt::ISODate) +
                       QString(" (poll %1)").arg(polls);
          record(lastServer);
          if (state == "WAITING") {
            persist();
            schedule(services.pollMs);
            return;
          }
          if (state == "FAILED" || state == "UNKNOWN") {
            record_response(response);
            fail("NCBI RID failed or expired: " + rid);
            return;
          }
          if (state == "READY" && !response.trimmed().startsWith('{')) {
            if (++readyRetries > 3) {
              fail("NCBI reports READY but has not returned JSON results. Use "
                   "Open RID at NCBI and save the diagnostic report; this job "
                   "can be resumed.");
              return;
            }
            schedule(services.pollMs);
            return;
          }
        }
        record("Result response received; parsing JSON.");
        accept_results(response);
      });
    }
  }
  void accept_results(const QByteArray &bytes) {
    try {
      if (resultBytes + std::size_t(bytes.size()) > 64 * 1024 * 1024)
        throw std::length_error(
            "Completed raw results exceed 64 MiB. Reduce targets or query "
            "scope; completed batches are retained.");
      auto parsed = parse_blast(bytes, batches[batch]);
      if (hits.size() + parsed.size() > 500000)
        throw std::length_error(
            "Job exceeds 500,000 hits. Reduce target count or query scope; "
            "completed results are retained.");
      hits.insert(hits.end(), parsed.begin(), parsed.end());
      completed.append(QJsonDocument::fromJson(bytes).object());
      resultBytes += bytes.size();
      ++batch;
      monitorStarted = 0;
      polls = 0;
      readyRetries = 0;
      if(batch==batches.size())finishedAt=QDateTime::currentDateTimeUtc().toString(Qt::ISODate);
      lastServer="Results received";
      ++historyRevision;
      rid.clear();
      openRid->setEnabled(false);
      if (!persist()) {
        set_running(false);
        refresh();
        status->setText("Results retained in memory, but the resumable job "
                        "could not be saved. Use Save job copy.");
        return;
      }
      refresh();
      if (batch == batches.size())
        next();
      else
        schedule(0);
    } catch (const std::exception &e) {
      record_response(bytes);
      fail(e.what());
    }
  }
  static void apply_cached_metadata(BlastHit& hit,const QJsonObject& cached) {
    hit.species=cached["species"].toString();
    hit.identifier=cached["identifier"].toString();
    hit.taxonomy=cached["taxonomy"].toString();
    hit.authors=cached["authors"].toString();
    hit.date=cached["date"].toString();
  }
  void begin_metadata() {
    if (running || hits.empty())
      return;
    std::set<QString> seen;
    accessions.clear();
    for (auto &h : hits) {
      if (metadataCache.contains(h.accession)) {
        const auto cached = metadataCache[h.accession].toObject();
        apply_cached_metadata(h,cached);
      } else if (seen.insert(h.accession).second)
        accessions.append(h.accession);
    }
    metadata = true;
    search_status(badge,"Fetching GenBank metadata","#fff0c2");
    set_running(true);
    ++generation;
    if (accessions.isEmpty())
      metadata_next();
    else
      schedule(0);
  }

  void metadata_next() {
    if (accessions.isEmpty()) {
      metadata = false;
      set_running(false);
      search_status(badge,"Completed","#d9f2dc");
      refresh();
      status->setText(
          QString(
              "Complete: %1 displayed hit rows. Job: %2. Unavailable fields "
              "remain blank; sequence release date uses GenBank creation metadata.")
              .arg(model.rows.size())
              .arg(jobPath));
      return;
    }
    const auto group = accessions.mid(0, 20);
    QUrl url(services.records);
    QUrlQuery q;
    q.addQueryItem("db", options.protein ? "protein" : "nuccore");
    q.addQueryItem("id", group.join(','));
    q.addQueryItem("rettype", options.protein ? "gp" : "gb");
    q.addQueryItem("retmode", "xml");
    q.addQueryItem("tool", "Kleiotide");
    q.addQueryItem("email", options.email);
    request(url, q.toString(QUrl::FullyEncoded).replace("+", "%2B").toUtf8(),
            [this, group](const QByteArray &bytes) {
              try {
                enrich_blast(hits, bytes);
                for (const auto &accession : group) {
                  for (const auto &h : hits)
                    if (h.accession == accession) {
                      metadataCache[accession] =
                          QJsonObject{{"species", h.species},
                                      {"identifier", h.identifier},
                                      {"taxonomy", h.taxonomy},
                                      {"authors", h.authors},
                                      {"date", h.date}};
                      break;
                    }
                }
                persist();
                accessions = accessions.mid(group.size());
                refresh();
                schedule(0);
              } catch (const std::exception &e) {
                fail(QString("Basic hits retained; metadata failed: ") +
                     e.what());
              }
            });
  }
  QString job_root() const {
    return services.jobDirectory.isEmpty()
      ? QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation)+"/blast-jobs"
      : services.jobDirectory;
  }
  static bool managed_job(const QFileInfo& file) {
    // User-exported copies, unrelated JSON and symlinks are outside history.
    static const QRegularExpression name("^[0-9a-f]{32}\\.json$");
    return file.isFile() && !file.isSymLink() && name.match(file.fileName()).hasMatch();
  }
  static QJsonObject read_job(const QString& path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size()>128*1024*1024)
      throw std::runtime_error("Cannot read job or job too large");
    const auto j=QJsonDocument::fromJson(file.readAll()).object();
    if(j["format"]!="Kleiotide BLAST job" || j["version"].toInt()!=1)
      throw std::runtime_error("Invalid BLAST job");
    return j;
  }
  void add_history_tab() {
    auto* page=new QWidget;
    auto* layout=new QVBoxLayout(page);
    auto* note=new QLabel("Select unfinished jobs to resume in order, or one completed search to open its saved results.");
    note->setWordWrap(true);
    layout->addWidget(note);
    history=new QTableWidget(0,8);
    history->setObjectName("blastHistory");
    history->setHorizontalHeaderLabels({"Started (local time)","Query","State","Database","Elapsed",
                                         "Last server status","Next check","RID"});
    history->setSelectionBehavior(QAbstractItemView::SelectRows);
    history->setSelectionMode(QAbstractItemView::ExtendedSelection);
    history->setEditTriggers(QAbstractItemView::NoEditTriggers);
    history->setWordWrap(false);
    history->setAlternatingRowColors(true);
    history->verticalHeader()->hide();
    history->horizontalHeader()->setSortIndicator(0,Qt::DescendingOrder);
    using enum ColumnWidth;
    size_preview_columns(history,{Contents,Fill,Contents,Contents,Contents,Contents,Contents,Contents});
    layout->addWidget(history,1);
    jobDetails=new QPlainTextEdit;
    jobDetails->setObjectName("blastJobDetails");
    jobDetails->setReadOnly(true);
    jobDetails->setMaximumHeight(145);
    jobDetails->setPlaceholderText("Select a job to inspect the query and monitoring details.");
    layout->addWidget(jobDetails);
    auto* actions=new QGridLayout;
    layout->addLayout(actions);
    resume=new QPushButton("Resume job…");
    resume->setObjectName("blastResume");
    resume->setToolTip("Monitor the saved request IDs in order. Each job asks for confirmation before contacting NCBI.");
    stop=new QPushButton("Stop monitoring");
    stop->setObjectName("blastStopMonitoring");
    stop->setToolTip("Stop checking this search and clear its resume queue. NCBI may still finish the request.");
    retrieve=new QPushButton("Retrieve results");
    retrieve->setObjectName("blastRetrieve");
    retrieve->setToolTip("Open the stored hits and metadata without sending another request.");
    clearHistory=new QPushButton("Clear BLAST history");
    clearHistory->setObjectName("blastClearHistory");
    deleteJob=new QPushButton("Delete selected job");
    deleteJob->setObjectName("blastDeleteJob");
    deleteJob->setToolTip("Remove the selected local job files. Stop monitoring active jobs first.");
    openJob=new QPushButton("Open job from file…");
    openJob->setObjectName("blastOpenJob");
    actions->addWidget(resume,0,0);
    actions->addWidget(stop,0,1);
    actions->addWidget(retrieve,0,2);
    actions->addWidget(openJob,1,0);
    actions->addWidget(deleteJob,1,1);
    actions->addWidget(clearHistory,1,2);
    tabs->addTab(page,"Recent BLAST searches");
    connect(tabs,&QTabWidget::currentChanged,this,[this](int tab){if(tab==2)refresh_history();});
    connect(history,&QTableWidget::itemSelectionChanged,this,[this]{
      history_controls();
      show_job_details();
    });
    connect(openJob,&QPushButton::clicked,this,[this]{
      load_job(QFileDialog::getOpenFileName(this,"Resume Kleiotide BLAST job",job_root(),"JSON (*.json)"));
    });
    connect(resume,&QPushButton::clicked,this,[this]{
      for(int row=0;row<history->rowCount();++row)
        if(history->item(row,0)->isSelected())pendingJobs.append(history->item(row,0)->data(Qt::UserRole).toString());
      resume_next();
    });
    connect(retrieve,&QPushButton::clicked,this,[this]{
      const auto selectedRows=history->selectionModel()->selectedRows();
      if(selectedRows.size()==1)load_job(selectedRows.front().data(Qt::UserRole).toString(),true);
    });
    connect(history,&QTableWidget::itemDoubleClicked,retrieve,[this]{retrieve->click();});
    history->installEventFilter(this);
    connect(stop,&QPushButton::clicked,this,[this]{
      const auto rows=history->selectionModel()->selectedRows();
      auto* owner=rows.isEmpty()?this:activeJobs.value(rows.front().data(Qt::UserRole).toString());
      if(owner && owner->running)owner->reject();
      refresh_history();
    });
    connect(deleteJob,&QPushButton::clicked,this,[this]{remove_jobs(true);});
    connect(clearHistory,&QPushButton::clicked,this,[this]{remove_jobs(false);});
  }
  bool eventFilter(QObject* object,QEvent* event) override {
    if(object==history && event->type()==QEvent::KeyPress) {
      auto* key=static_cast<QKeyEvent*>(event);
      if(key->key()==Qt::Key_Return || key->key()==Qt::Key_Enter) {
        if(!key->isAutoRepeat())retrieve->click();
        return true;
      }
    }
    return QDialog::eventFilter(object,event);
  }
  void remove_jobs(bool selectedOnly) {
    // Capture identities before confirmation. A timer or another session can
    // refresh and reorder the table while the question is open.
    QStringList paths;
    for(int row=0;row<history->rowCount();++row) {
      auto* key=history->item(row,0);
      if(!selectedOnly || key->isSelected())paths.append(key->data(Qt::UserRole).toString());
    }
    if(paths.isEmpty())return;
    const auto title=selectedOnly?"Delete selected job?":"Clear BLAST history?";
    const auto question=selectedOnly
        ? QString("Delete %1 selected BLAST job(s) from this computer, including their queries, results and request IDs?").arg(paths.size())
        : QString("Delete all automatically saved BLAST jobs on this computer for your account, including queries, results and pending request IDs?");
    if(QMessageBox::question(this,title,question+" This cannot be undone. Copies saved separately are kept.",
         QMessageBox::Yes|QMessageBox::Cancel,QMessageBox::Cancel)!=QMessageBox::Yes)return;
    int failed=0;
    for(const auto& path:paths) {
      if(!managed_job(QFileInfo(path)) || activeJobs.contains(path)){++failed;continue;}
      try {
        read_job(path);
        if(!QFile::remove(path))++failed;
        else {
          pendingJobs.removeAll(path);
          if(jobPath==path)jobPath.clear();
        }
      } catch(const std::exception&){++failed;}
    }
    ++historyRevision;
    refresh_history();
    if(failed)QMessageBox::warning(this,"BLAST history",QString("%1 job files could not be removed.").arg(failed));
  }
  void resume_next() {
    if(running || confirming)return;
    while(!pendingJobs.isEmpty() && !running){
      confirming=true;
      load_job(pendingJobs.takeFirst());
      confirming=false;
    }
  }
  void history_controls() {
    const auto rows=history->selectionModel()->selectedRows();
    bool canResume=!rows.isEmpty() && !running;
    for(const auto& item:rows)
      if(item.data(Qt::UserRole+1).toBool() || activeJobs.contains(item.data(Qt::UserRole).toString()))canResume=false;
    resume->setEnabled(canResume);
    retrieve->setEnabled(!running && rows.size()==1 && rows.first().data(Qt::UserRole+1).toBool());
    openJob->setEnabled(!running);
    stop->setEnabled(rows.isEmpty()?running:rows.size()==1 && activeJobs.contains(rows.first().data(Qt::UserRole).toString()));
    deleteJob->setEnabled(!rows.isEmpty() && std::none_of(rows.begin(),rows.end(),[](const auto& item){
      return activeJobs.contains(item.data(Qt::UserRole).toString());
    }));
    clearHistory->setEnabled(!running && activeJobs.isEmpty() && history->rowCount()>0);
  }
  static QString clock_text(const QDateTime& instant) {
    return instant.isValid()?instant.toLocalTime().toString("yyyy-MM-dd HH:mm:ss"):QString("—");
  }
  void refresh_history() {
    if(tabs->currentIndex()!=2)return;
    displayedRevision=historyRevision;
    QSignalBlocker block(history);
    QSet<QString> selectedPaths;
    for(const auto& item:history->selectionModel()->selectedRows())selectedPaths.insert(item.data(Qt::UserRole).toString());
    history->setSortingEnabled(false);
    history->setRowCount(0);
    for(const auto& file:QDir(job_root()).entryInfoList({"*.json"},QDir::Files|QDir::NoSymLinks)){
      if(!managed_job(file))continue;
      try {
        const auto path=file.absoluteFilePath();
        const auto j=read_job(path);
        const auto opts=j["options"].toObject();
        if(opts["local"].toBool() || opts["protein"].toBool()!=protein)continue;
        const auto saved=j["queries"].toArray();
        if(saved.isEmpty())continue;
        int count=j["batchCount"].toInt();
        if(!count){
          std::vector<BlastQuery> legacy;
          for(const auto& entry:saved)legacy.push_back({{},entry.toObject()["sequence"].toString(),{},{}});
          count=int(blast_batches(legacy).size());
        }
        const bool finished=j["batch"].toInt(-1)==count;
        const auto* owner=activeJobs.value(path);
        auto started=QDateTime::fromString(j["searchStarted"].toString(),Qt::ISODate);
        if(!started.isValid())started=file.birthTime();
        auto name=saved.first().toObject()["names"].toArray().at(0).toString();
        if(saved.size()>1)name+=QString(" (+%1)").arg(saved.size()-1);
        const auto state=owner?"Monitoring":finished?"Completed":j["rid"].toString().isEmpty()?"Unfinished":"Paused";
        const QStringList values{clock_text(started),name,state,opts["database"].toString(),{},
            j["lastServer"].toString("—"),{},j["rid"].toString()};
        const int row=history->rowCount();
        history->insertRow(row);
        for(int col=0;col<values.size();++col){
          auto* cell=new HistoryItem(values[col]);
          cell->setToolTip(values[col]);
          history->setItem(row,col,cell);
        }
        auto* key=history->item(row,0);
        key->setData(Qt::UserRole,path);
        key->setData(Qt::UserRole+1,finished);
        key->setData(Qt::UserRole+2,started);
        key->setData(Qt::UserRole+3,j["finishedAt"].toString().isEmpty()?file.lastModified():
            QDateTime::fromString(j["finishedAt"].toString(),Qt::ISODate));
      }catch(const std::exception&){continue;}
    }
    for(int row=0;row<history->rowCount();++row)
      if(selectedPaths.contains(history->item(row,0)->data(Qt::UserRole).toString()))
        history->selectionModel()->select(history->model()->index(row,0),QItemSelectionModel::Select|QItemSelectionModel::Rows);
    tick_history();
    show_job_details();
  }
  void tick_history() {
    if(tabs->currentIndex()!=2)return;
    // Keep cells from moving between rows during updates to the sort column.
    QSignalBlocker block(history);
    const int column=history->horizontalHeader()->sortIndicatorSection();
    if(column>=4)history->setSortingEnabled(false);
    for(int row=0;row<history->rowCount();++row){
      const auto* key=history->item(row,0);
      const auto* owner=activeJobs.value(key->data(Qt::UserRole).toString());
      const bool done=key->data(Qt::UserRole+1).toBool();
      const auto end=done?key->data(Qt::UserRole+3).toDateTime():QDateTime::currentDateTimeUtc();
      const auto elapsed=std::max<qint64>(0,key->data(Qt::UserRole+2).toDateTime().secsTo(end));
      history->item(row,4)->setData(Qt::UserRole,elapsed);
      history->item(row,4)->setText(QString("%1h %2m %3s").arg(elapsed/3600).arg(elapsed/60%60).arg(elapsed%60));
      if(owner) {
        history->item(row,5)->setText(owner->lastServer);
        history->item(row,5)->setToolTip(owner->lastServer);
        history->item(row,7)->setText(owner->rid);
      }
      history->item(row,6)->setText(owner?(owner->waitUntil?clock_text(QDateTime::fromMSecsSinceEpoch(owner->waitUntil)):"Checking…"):"Not scheduled");
    }
    if(!history->isSortingEnabled())history->setSortingEnabled(true);
    history_controls();
  }
  void show_job_details() {
    const auto rows=history->selectionModel()->selectedRows();
    jobDetails->clear();
    if(rows.isEmpty())return;
    if(rows.size()>1){jobDetails->setPlainText(QString("%1 jobs selected").arg(rows.size()));return;}
    try {
      const auto j=read_job(rows.front().data(Qt::UserRole).toString());
      QStringList queryText;
      for(const auto& entry:j["queries"].toArray()){
        const auto query=entry.toObject();
        QStringList names;
        for(const auto& alias:query["names"].toArray())names.append(alias.toString());
        queryText<<">"+names.join(", ")<<query["sequence"].toString();
        if(queryText.size()>=200){queryText<<"Further queries are available in the job file.";break;}
      }
      jobDetails->setPlainText(queryText.join('\n'));
    }catch(const std::exception& e){jobDetails->setPlainText(QString::fromUtf8(e.what()));}
  }
  void load_job(const QString& path,bool retrieveOnly=false) {
    if (path.isEmpty())
      return;
    try {
      if(activeJobs.contains(path))throw std::runtime_error("This job is already being monitored.");
      const auto j=read_job(path);
      auto nextOptions = BlastOptions::from_json(j["options"].toObject());
      if (nextOptions.local)
        throw std::runtime_error("Use Local BLAST for local jobs.");
      if (nextOptions.protein != protein)
        throw std::runtime_error(
            "Use the matching nucleotide/protein BLAST menu for this job");
      if (!nextOptions.error().isEmpty())
        throw std::runtime_error(nextOptions.error().toStdString());
      std::vector<BlastQuery> nextQueries;
      std::set<QString> ids;
      std::size_t residues = 0;
      for (const auto &value : j["queries"].toArray()) {
        const auto q = value.toObject();
        BlastQuery query;
        query.id = q["id"].toString();
        query.sequence = q["sequence"].toString();
        for (const auto &name : q["names"].toArray())
          query.names << name.toString();
        for (const auto &n : q["numbers"].toArray())
          query.numbers.push_back(n.toInt());
        if (!QRegularExpression("^q[0-9]+$").match(query.id).hasMatch() ||
            !ids.insert(query.id).second || query.names.isEmpty() ||
            query.sequence.isEmpty() || query.sequence.size() > 100000 ||
            !QRegularExpression("^[A-Z*]+$").match(query.sequence).hasMatch())
          throw std::runtime_error("Invalid saved query");
        residues += query.sequence.size();
        nextQueries.push_back(query);
        if (nextQueries.size() > 20000 || residues > 20000000)
          throw std::runtime_error("Saved job exceeds query limits");
      }
      std::set<int> numbers;
      bool someNumbered = false, someLegacy = false;
      int nameCount = 0;
      for (const auto &q : nextQueries) {
        nameCount += q.names.size();
        if (q.numbers.empty()) {
          someLegacy = true;
          continue;
        }
        someNumbered = true;
        if (q.numbers.size() != std::size_t(q.names.size()))
          throw std::runtime_error("Invalid saved query numbering");
        for (int n : q.numbers)
          if (n < 1 || !numbers.insert(n).second)
            throw std::runtime_error("Invalid saved query numbering");
      }
      if (someNumbered && (someLegacy || *numbers.rbegin() != nameCount))
        throw std::runtime_error("Invalid saved query numbering");
      auto nextBatches = blast_batches(nextQueries);
      const auto nextBatch = std::size_t(j["batch"].toInt(-1));
      auto nextCompleted = j["completed"].toArray();
      auto nextRid = j["rid"].toString();
      if (nextRid.compare("RTOE", Qt::CaseInsensitive) == 0)
        throw std::runtime_error("This saved job has no valid NCBI request ID. The earlier client read the server's RTOE field as a request ID.");
      if (nextQueries.empty() || nextBatch > nextBatches.size() ||
          nextCompleted.size() != int(nextBatch) ||
          (!nextRid.isEmpty() &&
           (!QRegularExpression("^[A-Za-z0-9-]{1,100}$")
                 .match(nextRid)
                 .hasMatch() ||
            nextOptions.toolkit() || nextBatch == nextBatches.size())))
        throw std::runtime_error("Invalid saved batch state");
      std::size_t nextBytes = 0;
      std::vector<BlastHit> nextHits;
      for (std::size_t i = 0; i < nextBatch; ++i) {
        const auto bytes =
            QJsonDocument(nextCompleted[int(i)].toObject()).toJson();
        nextBytes += bytes.size();
        if (nextBytes > 64 * 1024 * 1024)
          throw std::runtime_error("Saved results exceed 64 MiB");
        auto parsed = parse_blast(bytes, nextBatches[i]);
        if (nextHits.size() + parsed.size() > 500000)
          throw std::runtime_error("Saved hit count exceeds limit");
        nextHits.insert(nextHits.end(), parsed.begin(), parsed.end());
      }
      const auto resumeMessage =
          QString("Resume saved %1 / %2 job, batch %3/%4 (%5 unique "
                  "queries)?\nBackend: %6\nSaved options are used. Completed "
                  "results are retained and the saved RID is reused.")
              .arg(nextOptions.database, nextOptions.task)
              .arg(std::min(nextBatch + 1, nextBatches.size()))
              .arg(nextBatches.size())
              .arg(nextQueries.size())
              .arg(nextOptions.toolkit()
                       ? "NCBI BLAST+ executable: " + nextOptions.launcher
                       : QString("Built-in HTTPS"));
      if(retrieveOnly && nextBatch!=nextBatches.size())throw std::runtime_error("Resume the pending job first.");
      if (!retrieveOnly && !confirm_submission(this, "Resume NCBI search?", resumeMessage))
        return;
      if(activeJobs.contains(path) || !QFileInfo::exists(path))
        throw std::runtime_error("The job changed while awaiting confirmation. Reopen Recent BLAST searches.");
      diagnostics = j["diagnostics"].toArray();
      while (diagnostics.size() > 400)
        diagnostics.removeFirst();
      details->clear();
      for (qsizetype n = 0; n < diagnostics.size(); ++n)
        diagnostics[n] = diagnostics[n].toString().left(8192);
      for (const auto &entry : diagnostics)
        details->appendPlainText(entry.toString());
      record(
          retrieveOnly ? QString("Retrieved local results.") : "Resume confirmed; " +
          QString(nextOptions.toolkit()
                      ? "an interrupted BLAST+ batch is resubmitted explicitly"
                      : "saved HTTP RID retained"));
      monitorStarted = 0;
      checkingVersion = false;
      clientVersionChecked = false;
      polls = 0;
      readyRetries = 0;
      emptyReplies = 0;
      lastServer=j["lastServer"].toString();
      finishedAt=j["finishedAt"].toString();
      options = std::move(nextOptions);
      queries = std::move(nextQueries);
      batches = std::move(nextBatches);
      batch = nextBatch;
      resultBytes = nextBytes;
      completed = std::move(nextCompleted);
      searchTime=j["searchStarted"].toString();
      rid = std::move(nextRid);
      hits = std::move(nextHits);
      metadataCache = j["metadataSchema"].toInt()==2?j["metadata"].toObject():QJsonObject{};
      jobPath = path;
      if(retrieveOnly){
        for(auto& hit:hits){
          const auto cached=metadataCache.value(hit.accession).toObject();
          if(!cached.isEmpty())apply_cached_metadata(hit,cached);
        }
      }
      {
        QSignalBlocker blockIdentity(identity), blockCoverage(coverage),
            blockExpect(expect);
        identity->setValue(options.identity);
        coverage->setValue(options.coverage);
        expect->setValue(options.expect);
      }
      refresh();
      metadata = false;
      if(retrieveOnly){
        set_running(false);
        tabs->setCurrentIndex(1);
        openRid->setEnabled(false);
        search_status(badge,"Completed — saved results","#d9f2dc");
        status->setText(QString("Retrieved %1 hit rows from %2.").arg(model.rows.size()).arg(searchTime));
        return;
      }
      set_running(true);
      ++generation;
      schedule(rid.isEmpty() ? 0 : services.pollMs);
    } catch (const std::exception &e) {
      const auto message =
          QString("Could not resume job; current results retained: ") +
          e.what();
      status->setText(message);
      QMessageBox::warning(this, "Resume BLAST job", message);
    }
  }

  void export_table() {
    try {
      const auto path=choose_table_path(this,"blast_results.xlsx",source.get());if(path.isEmpty())return;
      QStringList versions;for(const auto& chunk:completed){const auto outputs=chunk.toObject()["BlastOutput2"].toArray();for(const auto& item:outputs){const auto value=item.toObject()["report"].toObject()["version"].toString();if(!value.isEmpty()&&!versions.contains(value))versions<<value;}}
      const auto bytes=report_bytes(path,blast_report(model.rows,options,searchTime,versions.join("; ")));
      const auto error=write_export_atomic(path,OutputFormat::Table,source.get(),[&](auto& out){out.write(bytes.constData(),bytes.size());});status->setText(error.isEmpty()?"Saved table: "+path:error);
    }catch(const std::exception& e){status->setText(e.what());}
  }

};
} // namespace
void blast_dialog(std::shared_ptr<Document> d,
                  const std::vector<SequenceId> &ids, bool protein,
                  QWidget *parent, BlastServices services, bool modeless) {
  if (protein) {
    local_blast_dialog(std::move(d), ids, true, parent);
    return;
  }
  if(modeless){try{std::vector<SequenceId> all;for(const auto& row:d->rows())all.push_back(row.id);auto snapshot=std::make_shared<Document>(d->subset(all));auto* dialog=new Dialog(std::move(snapshot),ids,false,parent,std::move(services));dialog->setWindowModality(Qt::NonModal);dialog->setModal(false);dialog->setAttribute(Qt::WA_DeleteOnClose);dialog->show();}catch(const std::bad_alloc&){QMessageBox::warning(parent,"BLAST query snapshot","Not enough memory to prepare the query snapshot. Try a smaller alignment.");}catch(const std::exception& e){QMessageBox::warning(parent,"BLAST query snapshot",QString::fromUtf8(e.what()));}return;}
  Dialog dialog(std::move(d), ids, false, parent, std::move(services));
  dialog.exec();
}
} // namespace kleiotide
