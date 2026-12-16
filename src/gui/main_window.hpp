#pragma once
#include "core/alignment.hpp"
#include "core/fasta.hpp"
#include "gui/residue_style.hpp"
#include <QMainWindow>
#include <QElapsedTimer>
#include <QStringList>
#include <functional>
#include <memory>
#include <vector>
class QAction;
class QCloseEvent;
class QDockWidget;
class QMenu;
class QTimer;
namespace kleiotide {
class AlignmentView;
class AlignmentOverview;
class ChromatogramPanel;
class MotifNavigator;
class SiteHighlighter;
class TranslationUI;
class RecoveryStore;
class RecoveryClaim;
struct AppPreferences;
enum class RenameOperation;
struct MafftConfiguration;
class MainWindow final : public QMainWindow {
public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;
    void offer_recovery(bool startup=false);
    void open_path(const QString& path);
    void open_paths(const QStringList& paths);
    bool is_empty_start_window() const {
        return !busy_ && path_.isEmpty() && inputOrigin_.isEmpty() && resultLabel_.isEmpty()
            && document_->rows().empty() && savedState_ == document_->state_id();
    }
    QString output_source_path() const { return path_.isEmpty() ? inputOrigin_ : path_; }
    const Document& current_document() const {return *document_;}
protected:
    void closeEvent(QCloseEvent*) override;
    void resizeEvent(QResizeEvent*) override;
    void changeEvent(QEvent*) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dropEvent(QDropEvent*) override;
    QMenu* createPopupMenu() override;
private:
    friend class TranslationUI;
    TranslationUI* translation_=nullptr;
    void load_files(const QStringList& paths, bool append);
    bool prepare_trace_edit();
    void paste(bool newDocument = false, bool atCaret = false);
    void paste_fragment();
    void save(bool saveAs = false, std::function<void()> onSuccess = {},bool exportFasta=false);
    void install_document(std::shared_ptr<Document> document, const QString& path, bool saved);
    void add_new_sequence();
    void set_sequence_type();
    void link_traces();
    void delete_traces();
    void call_double_peaks();
    void search_blast(bool protein,bool local=false);
    std::optional<PartitionId> active_partition() const;
    bool choose_edit_scope(const QString& title,bool alwaysAsk=false);
    std::optional<PartitionId> choose_destination_partition(const QString& title);
    bool add_rows_to_partition(PartitionId,std::vector<Record>,std::size_t position);
    void open_partition_result(std::shared_ptr<Document>,const QString& title,const QString& report={});
    void start_partition_mafft(MafftConfiguration,std::optional<Document::ColumnRange>,
                               std::vector<PartitionId>);
    std::shared_ptr<Document> analysis_scope(const QString& title,std::optional<Document::ColumnRange>& selected);
    std::shared_ptr<Document> trace_export_scope(const QString& title,bool multiple);
    bool apply_trace_operation(const QString& title,const std::function<bool(std::shared_ptr<Document>,const QString&)>&,
        const std::optional<std::vector<PartitionId>>& preselected = {});
    bool apply_trace_processing(const QString& title,const std::vector<SequenceId>& selected,
        const std::function<bool(std::shared_ptr<Document>,const std::vector<SequenceId>&,const QString&)>&);
    void delete_selected();
    void collapse_sequences();
    void merge_sequences(bool findOverlap);
    void export_trace();
    void export_traces();
    void sort_sequences(Document::Sort method);
    void align_mafft(bool columns);
    void align_mafft_selected();
    void align_mafft_templates(bool fragments);
    void start_mafft(MafftConfiguration,std::optional<Document::ColumnRange>,std::vector<PartitionId>);
    void show_mafft_report();
    void show_statistics();
    void show_composition();
    void show_distances(int report=0,bool sorting=false);
    void rename_from_table();
    void batch_rename(RenameOperation);
    void rename_one();
    void rename_sequence(SequenceId id);
    void copy_selected(bool fasta);
    void copy_clipboard();
    void cut_clipboard();
    void copy_fragment_clipboard(bool cut);
    void cut_selected();
    void group_action(int operation);
    void group_by_identity();
    void select_one_per_group();
    void quality_edit(bool trim);
    void choose_font();
    void apply_appearance(const AppPreferences&);
    void apply_theme(bool dark);
    bool darkMode_=false,themeApplied_=false;
    void apply_operational_preferences();
    AppPreferences current_appearance()const;
    void select_regex(bool sequences);
    enum class SelectionTool { TitlePrefix,TitleContains,TitleExact,DuplicateNames,DuplicateSequences,Motif,Random };
    void select_by_rule(SelectionTool);
    void run_row_selection(std::function<std::vector<SequenceId>(const Document&)>);
    void install_windows_update(const QString& installer);
    bool maybe_save(std::function<void()> continuation = {});
    void set_busy(bool busy, const QString& text = {});
    void update_state();
    void update_selection_state();
    int displayedMode_=-1;
    const Document* displayedDocument_=nullptr;
    std::uint64_t displayedState_=0;
    void update_toolbar_layout();
    void set_residue_palette(ResiduePalette);
    void set_residue_display(ResidueDisplay);
    std::shared_ptr<Document> document_;
    ChromatogramPanel* traces_ = nullptr;
    QDockWidget* traceDock_ = nullptr;
    MotifNavigator* motif_=nullptr;
    QDockWidget* motifDock_=nullptr;
    AlignmentOverview* overview_ = nullptr;
    AlignmentView* view_ = nullptr;
    SiteHighlighter* highlighter_=nullptr;
    std::vector<QAction*> mutatingActions_;
    QAction* undoAction_ = nullptr;
    QAction* redoAction_ = nullptr;
    QAction* deleteAction_ = nullptr;
    QString path_, inputOrigin_;
    QString resultLabel_,mafftReport_;
    std::uint64_t savedState_ = 0;
    bool nativePath_=false;
    FastaImport fastaImport_=FastaImport::NucleotideAndMasks;
    std::string session_view() const;
    void restore_view(const std::string& state);
    friend struct RecoveryCheck;
    void write_recovery(bool forced=false);
    void retire_recovery();
    void clear_recovered_claim();
    std::shared_ptr<RecoveryStore> recovery_;
    std::unique_ptr<RecoveryClaim> recoveryClaim_;
    QTimer* recoveryTimer_=nullptr;
    QElapsedTimer checkpointElapsed_,recoveryIdle_,recoveryAttempt_;
    QString recoveryStatus_="No recovery checkpoint has been written for this document.";
    bool openingRecovery_=false,consumeRecovery_=false;
    bool busy_ = false;
    int editMode_=2, gapMode_=0;
};
}

