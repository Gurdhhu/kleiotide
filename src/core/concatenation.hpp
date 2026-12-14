#pragma once
#include "core/alignment.hpp"

namespace kleiotide {
struct ConcatenationInput {
    std::string name;
    const Document* document = nullptr;
};

enum class SampleCoverage { Absent, Gaps, Unknown, Data };
struct ConcatenationSample {
    std::string name;
    std::vector<SequenceId> sources;
    std::vector<SampleCoverage> coverage;
    std::vector<std::size_t> knownSites;
};
struct ConcatenationPreview {
    RowKind molecule = RowKind::Nucleotide;
    std::vector<Partition> partitions;
    std::vector<std::size_t> excluded, unmapped, occupancy;
    std::vector<bool> ragged, hasSharedData;
    std::vector<std::size_t> samplesWithData, connectedGroup;
    std::vector<double> partitionMissingPercent;
    std::size_t connectedGroups = 0;
    double missingPercent = 0;
    std::size_t filteredSamples = 0;
    std::vector<ConcatenationSample> samples;
    std::size_t width = 0;
};

// A supplied mapping has the output name in its first field and one source
// name per input. Without it, use exact names or the supplied identifier rule.
using SampleIdentifier = std::function<std::string(std::size_t,std::string_view)>;
ConcatenationPreview preview_concatenation(
    const std::vector<ConcatenationInput>& inputs, RowKind molecule,
    const std::optional<std::vector<std::vector<std::string>>>& mapping = {},
    const SampleIdentifier& identifier = {}, std::size_t minimumPartitionsWithData = 0);
std::size_t known_site_count(std::string_view text, RowKind molecule);
ConcatenationPreview preview_partition_coverage(const Document&,std::size_t minimumPartitionsWithData=0,
                                                std::vector<SequenceId>* excludedRows=nullptr);
Document concatenate_alignments(const std::vector<ConcatenationInput>&, const ConcatenationPreview&);

std::vector<Partition> parse_partition_scheme(std::string_view text,std::size_t columns);

enum class PartitionFormat { Raxml, Nexus, RaxmlNg };
std::string partition_scheme(const std::vector<Partition>&,RowKind,PartitionFormat,
                             std::string_view proteinModel="LG",std::string_view nucleotideModel="GTR");
}
