#include "core/concatenation.hpp"

#include <algorithm>
#include <cctype>
#include <limits>
#include <numeric>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

namespace kleiotide {
namespace {
struct Coverage {
    SampleCoverage status;
    std::size_t knownSites;
};

Coverage coverage(std::string_view text,RowKind molecule) {
    bool unknown=false;
    std::size_t known=0;
    for (auto c : text) {
        if (is_gap(c)) continue;
        c=static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        const bool missing=c=='?' || (molecule==RowKind::Nucleotide ? c=='N' :
            c=='X' || c=='*' || c=='U' || c=='O');
        if (missing) unknown=true;
        else ++known;
    }
    return {known?SampleCoverage::Data:unknown?SampleCoverage::Unknown:SampleCoverage::Gaps,known};
}

std::size_t data_partitions(const ConcatenationSample& sample) {
    return static_cast<std::size_t>(std::count_if(sample.knownSites.begin(),sample.knownSites.end(),
                                                  [](auto count){return count!=0;}));
}

void summarize_coverage(ConcatenationPreview& result,std::size_t minimum) {
    const auto count=result.partitions.size();
    result.filteredSamples=std::erase_if(result.samples,[&](const auto& sample) {
        return data_partitions(sample)<minimum;
    });
    result.occupancy.resize(count+1);
    result.hasSharedData.resize(count);
    result.samplesWithData.resize(count);
    result.connectedGroup.resize(count);
    result.partitionMissingPercent.resize(count);
    std::vector<long double> knownByPartition(count);
    std::vector<std::size_t> parent(count);
    std::iota(parent.begin(),parent.end(),0);
    const auto root=[&](std::size_t index) {
        while (parent[index]!=index) {
            parent[index]=parent[parent[index]];
            index=parent[index];
        }
        return index;
    };
    for (const auto& sample:result.samples) {
        const auto occupied=data_partitions(sample);
        ++result.occupancy[occupied];
        std::optional<std::size_t> first;
        for (std::size_t i=0;i<count;++i) if (const auto known=sample.knownSites[i]) {
            ++result.samplesWithData[i];
            knownByPartition[i]+=known;
            result.hasSharedData[i]=result.hasSharedData[i] || occupied>=2;
            if (first) parent[root(i)]=root(*first);
            else first=i;
        }
    }
    const auto n=result.samples.size();
    const auto missing=[](long double known,long double total) {
        return total?static_cast<double>(100*(total-known)/total):0;
    };
    const auto known=std::accumulate(knownByPartition.begin(),knownByPartition.end(),0.0L);
    result.missingPercent=missing(known,static_cast<long double>(result.width)*n);
    std::unordered_map<std::size_t,std::size_t> group;
    for (std::size_t i=0;i<count;++i) {
        if (result.samplesWithData[i])
            result.connectedGroup[i]=group.try_emplace(root(i),group.size()+1).first->second;
        result.partitionMissingPercent[i]=missing(knownByPartition[i],static_cast<long double>(result.partitions[i].width)*n);
    }
    result.connectedGroups=group.size();
}

void validate_sample(std::string_view name) {
    if (name.find_first_not_of(" \t")==std::string_view::npos ||
        name.find_first_of("\r\n")!=std::string_view::npos || name.find('\0')!=std::string_view::npos)
        throw std::invalid_argument("An output sample name is empty or invalid.");
}

std::string scheme_name(std::string_view name) {
    std::string result;
    for (unsigned char c : name)
        result+=(c>='a'&&c<='z')||(c>='A'&&c<='Z')||(c>='0'&&c<='9')?static_cast<char>(c):'_';
    if (result.empty() || !std::isalpha(static_cast<unsigned char>(result.front()))) result="part_"+result;
    return result;
}
}

ConcatenationPreview preview_concatenation(
        const std::vector<ConcatenationInput>& inputs,RowKind molecule,
        const std::optional<std::vector<std::vector<std::string>>>& mapping,
        const SampleIdentifier& identifier,std::size_t minimumPartitionsWithData) {
    if (inputs.size()<2) throw std::invalid_argument("Add at least two input alignments.");
    if (molecule!=RowKind::Nucleotide && molecule!=RowKind::Protein)
        throw std::invalid_argument("Choose nucleotide or protein alignments.");
    if (minimumPartitionsWithData>inputs.size()) throw std::invalid_argument("The minimum exceeds the number of partitions.");
    ConcatenationPreview result;
    result.molecule=molecule;
    std::unordered_set<std::string> names,partitionNames;
    std::unordered_map<std::string,std::size_t> sampleIndices;
    std::vector<std::unordered_map<std::string,SequenceId>> sourceNames(inputs.size());
    std::vector<std::unordered_map<SequenceId,Coverage>> sourceCoverage(inputs.size());
    if (mapping) {
        for (const auto& row : *mapping) {
            if (row.size()!=inputs.size()+1) throw std::invalid_argument("A mapping row has the wrong number of fields.");
            validate_sample(row.front());
            if (!names.insert(row.front()).second) throw std::invalid_argument("Duplicate output sample: "+row.front());
            result.samples.push_back({row.front(),std::vector<SequenceId>(inputs.size()),std::vector<SampleCoverage>(inputs.size()),std::vector<std::size_t>(inputs.size())});
        }
    }
    for (std::size_t i=0;i<inputs.size();++i) {
        const auto& input=inputs[i];
        if (!input.document || !input.document->partitions().empty())
            throw std::invalid_argument("Expand existing input partitions before concatenating.");
        if (input.name.find_first_not_of(" \t")==std::string::npos ||
            input.name.find_first_of("\r\n\t")!=std::string::npos || input.name.find('\0')!=std::string::npos)
            throw std::invalid_argument("Enter a nonempty, single-line partition name.");
        if (!partitionNames.insert(input.name).second)
            throw std::invalid_argument("Duplicate partition name: "+input.name);
        std::size_t width=0,minimum=std::numeric_limits<std::size_t>::max();
        for (const auto& row : input.document->rows()) {
            if (row.kind!=molecule) continue;
            width=std::max(width,row.symbols.size());minimum=std::min(minimum,row.symbols.size());
            sourceCoverage[i].emplace(row.id,coverage(row.symbols.text(),row.kind));
            const auto key=identifier?identifier(i,row.name):row.name;
            if (key.empty()) throw std::invalid_argument(input.name+": no identifier in “"+row.name+"”.");
            const auto [at,unique]=sourceNames[i].emplace(key,row.id);
            if (!unique) {
                if (!mapping) throw std::invalid_argument(input.name+": duplicated match key “"+key+"”.");
                at->second=0;
            }
            if (!mapping) {
                const auto [index,added]=sampleIndices.emplace(key,result.samples.size());
                if (added) {
                    validate_sample(key);
                    result.samples.push_back({key,std::vector<SequenceId>(inputs.size()),std::vector<SampleCoverage>(inputs.size()),std::vector<std::size_t>(inputs.size())});
                }
                auto& sample=result.samples[index->second];
                sample.sources[i]=row.id;
                const auto& sites=sourceCoverage[i].at(row.id);
                sample.coverage[i]=sites.status;
                sample.knownSites[i]=sites.knownSites;
            }
        }
        if (!width) throw std::invalid_argument(input.name+": no eligible sequences with a nonzero width.");
        if (result.width>std::string{}.max_size()-width)
            throw std::length_error("Concatenation exceeds the supported alignment width.");
        result.width+=width;
        result.partitions.push_back({i+1,input.name,width,input.document->translation_settings()});
        result.ragged.push_back(minimum!=width);
        result.excluded.push_back(input.document->rows().size()-sourceCoverage[i].size());
        result.unmapped.push_back(0);
        if (!mapping) continue;
        std::unordered_set<SequenceId> used;
        for (std::size_t j=0;j<mapping->size();++j) {
            const auto& name=(*mapping)[j][i+1];
            if (name.empty()) continue;
            const auto found=sourceNames[i].find(name);
            auto id=found==sourceNames[i].end()?0:found->second;
            // A literal FASTA name takes precedence over the explicit row-ID syntax.
            if (found==sourceNames[i].end() && name.starts_with("@id:"))
                for (const auto& row : input.document->rows())
                    if (row.kind==molecule && name=="@id:"+std::to_string(row.id)) { id=row.id;break; }
            if (!id) throw std::invalid_argument(input.name+": mapping row "+std::to_string(j+1)+" has a missing or ambiguous source name “"+name+"”.");
            if (!used.insert(id).second) throw std::invalid_argument(input.name+": a source sequence is assigned to more than one sample.");
            result.samples[j].sources[i]=id;
            const auto& sites=sourceCoverage[i].at(id);
            result.samples[j].coverage[i]=sites.status;
            result.samples[j].knownSites[i]=sites.knownSites;
        }
        result.unmapped[i]=sourceCoverage[i].size()-used.size();
    }
    if (result.samples.empty()) throw std::invalid_argument("The selected matching method produced no samples.");
    summarize_coverage(result,minimumPartitionsWithData);
    return result;
}

std::size_t known_site_count(std::string_view text,RowKind molecule) {
    return coverage(text,molecule).knownSites;
}

ConcatenationPreview preview_partition_coverage(const Document& document,std::size_t minimum,
                                                std::vector<SequenceId>* excludedRows) {
    ConcatenationPreview result;
    result.partitions=document.partitions();
    result.width=document.columns();
    if (excludedRows) excludedRows->clear();
    if (result.partitions.empty()) return result;
    for (const auto& row:document.rows()) {
        if (row.kind==RowKind::Mask) continue;
        ConcatenationSample sample;
        sample.name=row.name;
        std::size_t start=0;
        for (const auto& part:result.partitions) {
            const auto sites=coverage(std::string_view(row.symbols.text()).substr(start,part.width),row.kind);
            sample.knownSites.push_back(sites.knownSites);
            sample.coverage.push_back(sites.status);
            start+=part.width;
        }
        if (excludedRows && data_partitions(sample)<minimum) excludedRows->push_back(row.id);
        result.samples.push_back(std::move(sample));
    }
    summarize_coverage(result,minimum);
    return result;
}

Document concatenate_alignments(const std::vector<ConcatenationInput>& inputs,const ConcatenationPreview& preview) {
    std::vector<Record> records;
    std::vector<SequenceId> ids;
    std::vector<SequenceGroup> groups;
    records.reserve(preview.samples.size());
    ids.reserve(preview.samples.size());
    for (const auto& sample : preview.samples) {
        Record record{sample.name,{},preview.molecule};
        record.symbols.reserve(preview.width);
        const SequenceGroup* group=nullptr;
        bool groupConflict=false,ungrouped=false;
        for (std::size_t i=0;i<inputs.size();++i) {
            const auto offset=record.symbols.size();
            if (sample.sources[i]) {
                const auto& source=*inputs[i].document;
                const auto& row=source.sequence(sample.sources[i]);
                record.symbols+=row.symbols.text();
                if (row.trace) record.traceSpans.push_back({offset,preview.partitions[i].width,row.trace});
                for (auto span : row.traceSpans) {
                    span.start+=offset;
                    record.traceSpans.push_back(std::move(span));
                }
                for (const auto& mark : row.cellMarks) record.cellMarks.push_back({offset+mark.start,offset+mark.end,mark.color});
                if (const auto* current=source.group(row.groupId)) {
                    if (group && (group->name!=current->name || group->color!=current->color)) groupConflict=true;
                    group=current;
                } else ungrouped=true;
            }
            record.symbols.resize(offset+preview.partitions[i].width,'~');
        }
        if (group && !groupConflict && !ungrouped) {
            const auto found=std::find_if(groups.begin(),groups.end(),[group](const auto& g){return g.name==group->name;});
            if (found==groups.end()) {
                groups.push_back({groups.size()+1,group->name,group->color});
                record.groupId=groups.back().id;
            } else if (found->color==group->color) record.groupId=found->id;
        }
        records.push_back(std::move(record));
        ids.push_back(ids.size()+1);
    }
    Document result;
    const auto nextGroup=groups.size()+1;
    result.restore_session(std::move(records),ids,ids.size()+1,std::move(groups),nextGroup);
    result.restore_partitions(preview.partitions);
    return result;
}

std::string partition_scheme(const std::vector<Partition>& partitions,RowKind molecule,
                             PartitionFormat format,std::string_view proteinModel,std::string_view nucleotideModel) {
    if (partitions.empty()) throw std::invalid_argument("The alignment has no partitions.");
    const bool nexus=format==PartitionFormat::Nexus;
    const auto model=molecule==RowKind::Protein?proteinModel:
        format==PartitionFormat::RaxmlNg?nucleotideModel:std::string_view("DNA");
    if (!nexus && (model.empty() || model.find_first_of(" \t\r\n,=")!=std::string_view::npos))
        throw std::invalid_argument("Enter a valid model name.");
    std::string result=nexus?"#NEXUS\nBEGIN SETS;\n":"";
    std::unordered_set<std::string> used;
    std::size_t offset=0;
    for (const auto& part : partitions) {
        const auto base=scheme_name(part.name);
        auto label=base;
        for (std::size_t suffix=2;!used.insert(label).second;++suffix) label=base+"_"+std::to_string(suffix);
        result+=nexus?"  CHARSET ":std::string(model)+", ";
        result+=label+" = "+std::to_string(offset+1)+"-"+std::to_string(offset+part.width)+(nexus?";\n":"\n");
        offset+=part.width;
    }
    if (nexus) result+="END;\n";
    return result;
}
}
