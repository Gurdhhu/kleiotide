#pragma once
#include "core/merge.hpp"
#include "gui/residue_style.hpp"
#include <QAbstractScrollArea>

namespace kleiotide {
class MergeTraces final : public QAbstractScrollArea {
public:
    explicit MergeTraces(QWidget* parent);
    void show_column(const MergePlan&, std::optional<std::size_t>, ResiduePalette,
                     const CustomResidueColors&);
protected:
    void paintEvent(QPaintEvent*) override;
    void resizeEvent(QResizeEvent*) override;
private:
    struct Snippet {
        QString label;
        std::shared_ptr<const TraceLink> link;
        double center, radius;
    };
    void update_range();
    int row_height() const;
    std::vector<Snippet> snippets_;
    ResiduePalette colors_=ResiduePalette::Classic;
    CustomResidueColors custom_=default_residue_colors();
    QString emptyText_;
};
}
