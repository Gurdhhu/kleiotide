#pragma once

#include <initializer_list>

class QSortFilterProxyModel;
class QTableView;

namespace kleiotide {

enum class ColumnWidth { Fill, Contents, Heading, DoubleHeading, TripleHeading, PaddedHeading };

// Set initial widths from the current model, then keep manual adjustments.
void size_preview_columns(QTableView* table, std::initializer_list<ColumnWidth> widths);
void size_rename_columns(QTableView* table);
void size_blast_columns(QTableView* table, bool local);
QSortFilterProxyModel* sort_preview_table(QTableView* table);

}
