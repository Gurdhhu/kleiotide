#pragma once
#include <QString>

namespace kleiotide {
class Document;
void copy_sequence_alignment(const Document& alignment, const QString& fasta);
}
