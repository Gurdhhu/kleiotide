#pragma once
#include "core/concatenation.hpp"
#include "core/fasta.hpp"

#include <memory>
class QWidget;
class QString;

namespace kleiotide {
std::shared_ptr<Document> concatenate_dialog(QWidget* parent,FastaImport defaultType,const Document& current);
bool manage_partitions_dialog(QWidget* parent,Document& document,std::optional<std::size_t> selectedColumn);
void export_partitions_dialog(QWidget* parent,const Document& document);
std::optional<std::vector<PartitionId>> choose_partition_scope(
    QWidget* parent,const Document& document,const QString& title,bool multiple=true,
    std::optional<PartitionId> initial={});
}
