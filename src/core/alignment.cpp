#include "core/alignment.hpp"
#include "core/translation.hpp"
#include "core/collapse.hpp"
#include <algorithm>
#include <cctype>
#include <iterator>
#include <limits>
#include <span>
#include <stdexcept>
#include <unordered_set>
#include <unordered_map>

namespace kleiotide {
namespace {
std::size_t residues(std::string_view text) {
    return static_cast<std::size_t>(std::count_if(text.begin(), text.end(),
        [](char c) { return !is_gap(c); }));
}
void merge_cell_ranges(std::vector<CellRange>& ranges) {
    std::sort(ranges.begin(),ranges.end(),[](const auto& a,const auto& b){return a.start<b.start;});
    std::size_t count=0;
    for(const auto range:ranges){
        if(range.start>=range.end)continue;
        if(count&&range.color==ranges[count-1].color&&range.start<=ranges[count-1].end)ranges[count-1].end=std::max(ranges[count-1].end,range.end);
        else ranges[count++]=range;
    }
    ranges.resize(count);
}
void retain_cells(std::vector<Document::CellTransfer>& transfers,std::size_t before,
                  std::size_t after,std::size_t length=1) {
    if(!length)return;
    if(!transfers.empty()){
        auto& last=transfers.back();
        if(last.before+last.length==before&&last.after+last.length==after){
            last.length+=length;
            return;
        }
    }
    transfers.push_back({before,after,length});
}
void validate_name(const std::string& name) {
    const bool blank = std::all_of(name.begin(), name.end(), [](char c) {
        return c == ' ' || c == '\t';
    });
    if (blank || name.find_first_of("\r\n") != std::string::npos || name.find('\0') != std::string::npos)
        throw std::invalid_argument("A sequence name must be nonblank and contain no newline or null byte.");
}
struct IdReservation {
    SequenceId& next;SequenceId before;bool committed=false;
    explicit IdReservation(SequenceId& value):next(value),before(value){}
    ~IdReservation(){if(!committed)next=before;}
};
constexpr std::size_t rankBlockSize = 1024;
std::string normalize_symbols(std::string_view text,RowKind kind) {
    if(kind==RowKind::Nucleotide)return normalize_nucleotides(text);
    if(kind!=RowKind::Mask&&kind!=RowKind::Protein)throw std::invalid_argument("Unknown sequence type.");
    std::string result;result.reserve(text.size());
    for(char c:text){if(!is_row_symbol(c,kind))throw std::invalid_argument(kind==RowKind::Protein?"Unsupported amino-acid symbol. Use one-letter amino-acid codes, B/Z/J/X/U/O, *, ? or gaps.":"Mask symbols must be printable ASCII without spaces or '>'.");result+=c=='.'?'~':c;}
    return result;
}
}
bool is_mask_symbol(char c) noexcept {return c>='!'&&c<='~'&&c!='>';}
std::array<unsigned,4> nucleotide_votes(char c) noexcept {
    if(c>='a'&&c<='z')c=static_cast<char>(c-'a'+'A');
    switch(c){
    case 'A':return {6,0,0,0};case 'C':return {0,6,0,0};case 'G':return {0,0,6,0};case 'T':case 'U':return {0,0,0,6};
    case 'R':return {3,0,3,0};case 'Y':return {0,3,0,3};case 'S':return {0,3,3,0};case 'W':return {3,0,0,3};case 'K':return {0,0,3,3};case 'M':return {3,3,0,0};
    case 'B':return {0,2,2,2};case 'D':return {2,0,2,2};case 'H':return {2,2,0,2};case 'V':return {2,2,2,0};default:return {};
    }
}
bool is_gap(char symbol) noexcept {
    return symbol == '-' || symbol == '~' || symbol == '.';
}
bool is_nucleotide_symbol(char symbol) noexcept {
    if (symbol >= 'a' && symbol <= 'z') symbol = static_cast<char>(symbol - 'a' + 'A');
    return std::string_view("ACGTURYSWKMBDHVN-~.?").find(symbol) != std::string_view::npos;
}
bool is_protein_symbol(char symbol) noexcept {
    if(symbol>='a'&&symbol<='z')symbol=static_cast<char>(symbol-'a'+'A');
    return std::string_view("ACDEFGHIKLMNPQRSTVWYBZJXUO*?-~.").find(symbol)!=std::string_view::npos;
}
bool is_row_symbol(char symbol,RowKind kind) noexcept {
    switch(kind){case RowKind::Nucleotide:return is_nucleotide_symbol(symbol);case RowKind::Protein:return is_protein_symbol(symbol);case RowKind::Mask:return is_mask_symbol(symbol);default:return false;}
}
RowKind inferred_row_kind(std::string_view text) noexcept {
    return std::all_of(text.begin(),text.end(),is_nucleotide_symbol)?RowKind::Nucleotide:RowKind::Mask;
}
std::string_view row_kind_name(RowKind kind) noexcept {
    switch(kind){case RowKind::Nucleotide:return "Nucleotide";case RowKind::Protein:return "Protein";case RowKind::Mask:return "Mask";default:return "Unknown";}
}
std::string normalize_nucleotides(std::string_view text) {
    std::string result;
    result.reserve(text.size());
    for (char c : text) {
        if (!is_nucleotide_symbol(c))
            throw std::invalid_argument("Unsupported nucleotide symbol.");
        result.push_back(c == '.' ? '~' : c);
    }
    return result;
}
SequenceBuffer::SequenceBuffer(std::string text,RowKind kind)
    : text_(normalize_symbols(text,kind)), residueCount_(residues(text_)) {}
void SequenceBuffer::replace(std::size_t start, std::size_t count,
                             std::string_view replacement) {
    const auto oldCount = residues(std::string_view(text_).substr(start, count));
    text_.replace(start, count, replacement);
    residueCount_ = residueCount_ - oldCount + residues(replacement);
    rankValid_ = false;
}
std::size_t SequenceBuffer::residue_rank(std::size_t end) const {
    if (end > text_.size()) throw std::out_of_range("Residue coordinate outside sequence.");
    if (!rankValid_) {
        rankBlocks_.clear();
        rankBlocks_.reserve(text_.size() / rankBlockSize + 1);
        rankBlocks_.push_back(0);
        std::size_t count = 0;
        for (std::size_t i = 0; i < text_.size(); ++i) {
            count += !is_gap(text_[i]);
            if ((i + 1) % rankBlockSize == 0) rankBlocks_.push_back(count);
        }
        rankValid_ = true;
    }
    const auto block = end / rankBlockSize;
    return rankBlocks_[block] + residues(std::string_view(text_).substr(
        block * rankBlockSize, end % rankBlockSize));
}
Document::RowIndex Document::make_index(const std::vector<Sequence>& rows) {
    RowIndex result;result.reserve(rows.size());
    for(std::size_t i=0;i<rows.size();++i)
        if(!result.emplace(rows[i].id,i).second)throw std::invalid_argument("Repeated sequence ID.");
    return result;
}
const Sequence* Document::find_sequence(SequenceId id) const noexcept {
    const auto it=rowIndex_.find(id);return it==rowIndex_.end()?nullptr:&rows_[it->second];
}
const Sequence& Document::sequence(SequenceId id) const {
    if(const auto* row=find_sequence(id))return *row;
    throw std::out_of_range("Unknown sequence ID.");
}
Sequence& Document::mutable_sequence(SequenceId id) {
    const auto it=rowIndex_.find(id);
    if(it==rowIndex_.end())throw std::out_of_range("Unknown sequence ID.");
    return rows_[it->second];
}
std::size_t Document::columns() const noexcept {
    std::size_t result = 0;
    if (!partitions_.empty()) { for (const auto& part : partitions_) result+=part.width; return result; }
    for (const auto& row : rows_) result = std::max(result, row.symbols.size());
    return result;
}
std::vector<Sequence> Document::make_rows(std::vector<Record> records,const std::vector<SequenceGroup>* catalog) {
    if(!catalog)catalog=&groups_;
    std::unordered_set<GroupId> groupIds;for(const auto& g:*catalog)groupIds.insert(g.id);
    std::vector<Sequence> result;
    result.reserve(records.size());
    auto next=nextSequenceId_;
    for (auto& r : records) {
        validate_name(r.name);
        if(r.groupId&&!groupIds.contains(r.groupId))throw std::invalid_argument("Unknown sequence group.");
        if(r.kind==RowKind::Automatic)r.kind=inferred_row_kind(r.symbols);
        if(r.representation!=RowRepresentation::AlignedSymbols&&r.representation!=RowRepresentation::CodonSpans)throw std::invalid_argument("Unsupported sequence representation.");
        normalize_legacy_protein(r);
        SequenceBuffer buffer(std::move(r.symbols),r.kind);
        if(next==std::numeric_limits<SequenceId>::max())throw std::overflow_error("Sequence ID space exhausted.");
        result.push_back({next++, std::move(r.name), std::move(buffer),r.kind,std::move(r.trace),r.representation,r.groupId,std::move(r.protein)});
        auto& row=result.back();
        validate_trace(row);validate_protein_layout(row);
        if (!r.traceSpans.empty() && (row.kind!=RowKind::Nucleotide || row.trace))
            throw std::invalid_argument("Trace spans require a nucleotide row without a whole-row trace.");
        std::size_t end=0;
        for (const auto& span : r.traceSpans) {
            if (!span.link || !span.width || span.start<end || span.start>row.symbols.size() ||
                span.width>row.symbols.size()-span.start)
                throw std::invalid_argument("Invalid trace span.");
            end=span.start+span.width;
            Sequence slice{row.id,row.name,SequenceBuffer(row.symbols.text().substr(span.start,span.width)),row.kind,span.link};
            validate_trace(slice);
        }
        for (const auto& mark : r.cellMarks)
            if (mark.start>=mark.end || mark.end>row.symbols.size()) throw std::invalid_argument("Invalid marked cells.");
        merge_cell_ranges(r.cellMarks);
        row.cellMarks=std::move(r.cellMarks);
        row.traceSpans=std::move(r.traceSpans);
    }
    nextSequenceId_=next;return result;
}
void Document::load(std::vector<Record> records,TranslationSettings translation) {
    validate_translation_settings(translation);
    IdReservation ids(nextSequenceId_);
    const std::vector<SequenceGroup> empty;auto rows = make_rows(std::move(records),&empty); // Validate before mutation.
    auto index=make_index(rows);
    groups_.clear();nextGroupId_=1;partitions_.clear();editPartitionScope_.reset();translation_=std::move(translation);
    rows_.swap(rows);rowIndex_.swap(index);ids.committed=true;
    undo_.clear();
    redo_.clear();
    stateId_ = nextStateId_++; contentId_ = nextContentId_++;contentChangeCount_=contentChangeNext_=0;
}
void Document::restore_session(std::vector<Record> records,const std::vector<SequenceId>& ids,SequenceId next,std::vector<SequenceGroup> groups,GroupId nextGroup,TranslationSettings translation) {
    validate_translation_settings(translation);
    if(records.size()!=ids.size()||!next||!nextGroup)throw std::invalid_argument("Invalid session IDs.");
    std::unordered_set<SequenceId> unique;for(auto id:ids)if(!id||id>=next||!unique.insert(id).second)throw std::invalid_argument("Invalid or repeated session row ID.");
    Document result;result.translation_=std::move(translation);auto patch=result.group_patch(std::move(groups),{});for(const auto& g:patch.other)if(g.id>=nextGroup)throw std::invalid_argument("Invalid next group ID.");
    result.groups_=std::move(patch.other);result.nextGroupId_=nextGroup;result.rows_=result.make_rows(std::move(records));
    for(std::size_t i=0;i<ids.size();++i)result.rows_[i].id=ids[i];
    result.rowIndex_=make_index(result.rows_);
    result.nextSequenceId_=next;result.stateId_=result.nextStateId_++;result.contentId_=result.nextContentId_++;*this=std::move(result);
}
void Document::append(std::vector<Record> records){insert_records(std::move(records),rows_.size());}
void Document::insert_records(std::vector<Record> records,std::size_t position,std::optional<std::vector<SequenceGroup>> catalog){
    insert_records(std::move(records),position,std::move(catalog),{});
}
void Document::insert_records(std::vector<Record> records,std::size_t position,
                              std::optional<std::vector<SequenceGroup>> catalog,
                              const std::vector<Partition>& initialPartitions){
    if(position>rows_.size())throw std::out_of_range("Paste position outside alignment.");
    if(records.empty())return;
    if (!partitions_.empty()) {
        const auto width=columns();
        for (const auto& record : records)
            if (record.symbols.size()!=width || record.trace)
                throw std::invalid_argument("Choose a partition for the new sequences.");
    }
    IdReservation ids(nextSequenceId_);
    Command command;command.cost=sizeof(Command)+sizeof(RowSplice);
    if(catalog){auto patch=group_patch(std::move(*catalog),{});command.cost+=sizeof(GroupPatch)+patch.assignments.size()*sizeof(GroupAssignment);for(const auto& g:groups_)command.cost+=sizeof(SequenceGroup)+g.name.size();for(const auto& g:patch.other)command.cost+=sizeof(SequenceGroup)+g.name.size();command.edits.emplace_back(std::move(patch));}
    const auto* incoming=catalog?&std::get<GroupPatch>(command.edits.front()).other:&groups_;
    auto rows=make_rows(std::move(records),incoming);
    for(const auto& r:rows)command.cost+=r.name.size()+r.symbols.size()+sizeof(Sequence)+trace_storage_bytes(r.trace)+protein_storage_bytes(r.protein);
    if (!initialPartitions.empty()) {
        if (!rows_.empty() || !partitions_.empty()) throw std::invalid_argument("Paste requires an empty alignment.");
        for (const auto& part:initialPartitions) command.cost+=sizeof(Partition)+part.name.size();
        command.edits.emplace_back(PartitionPatch{initialPartitions});
    }
    command.edits.emplace_back(RowSplice{position,0,rows.size(),{},std::move(rows)});execute(std::move(command));ids.committed=true;
}
Document Document::derive(std::vector<Record> records)const {
    if (!partitions_.empty()) throw std::invalid_argument("Derive a partition result from a local alignment.");
    if(records.size()!=rows_.size())throw std::invalid_argument("Derived alignment must retain every source row.");
    for(std::size_t i=0;i<rows_.size();++i){if(records[i].kind==RowKind::Automatic)records[i].kind=inferred_row_kind(records[i].symbols);
        if(records[i].name!=rows_[i].name||records[i].kind!=rows_[i].kind||records[i].representation!=rows_[i].representation||records[i].groupId!=rows_[i].groupId)throw std::invalid_argument("Derived alignment must preserve names, row types and representations.");
        const auto& original=rows_[i];
        auto& result=records[i];
        if (original.symbols.text()==result.symbols) {
            if (result.traceSpans.empty()) result.traceSpans=original.traceSpans;
            if (result.cellMarks.empty()) result.cellMarks=original.cellMarks;
            continue;
        }
        if (original.traceSpans.empty() && original.cellMarks.empty()) continue;
        std::vector<std::size_t> oldColumns,newColumns;
        std::string oldCalls,newCalls;
        const auto collect=[](std::string_view text,std::vector<std::size_t>& columns,std::string& calls) {
            for (std::size_t c=0;c<text.size();++c) if (!is_gap(text[c])) {
                columns.push_back(c);
                const auto symbol=static_cast<unsigned char>(text[c]);
                const auto upper=static_cast<char>(std::toupper(symbol));
                calls.push_back(upper=='U'?'T':upper);
            }
        };
        collect(original.symbols.text(),oldColumns,oldCalls);
        collect(result.symbols,newColumns,newCalls);
        bool reversed=false;
        if (oldCalls!=newCalls && original.kind==RowKind::Nucleotide) {
            std::reverse(oldCalls.begin(),oldCalls.end());
            for (auto& symbol : oldCalls) symbol=trace_complement(symbol);
            reversed=oldCalls==newCalls;
        }
        if (oldCalls!=newCalls) {
            if (!original.traceSpans.empty())
                throw std::invalid_argument("The realignment could not preserve independent trace mappings.");
            continue;
        }
        const auto target=[&](std::size_t ordinal) {
            return newColumns.at(reversed?newColumns.size()-1-ordinal:ordinal);
        };
        if (result.traceSpans.empty()) for (const auto& span : original.traceSpans) {
            const auto first=original.symbols.residue_rank(span.start);
            const auto last=original.symbols.residue_rank(span.start+span.width);
            if (first==last) continue;
            const auto a=target(first),b=target(last-1);
            result.traceSpans.push_back({std::min(a,b),std::max(a,b)-std::min(a,b)+1,
                                        reversed?reversed_trace(span.link):span.link});
        }
        std::sort(result.traceSpans.begin(),result.traceSpans.end(),[](const auto& a,const auto& b){return a.start<b.start;});
        if (result.cellMarks.empty()) for (const auto& mark : original.cellMarks) {
            const auto first=original.symbols.residue_rank(mark.start);
            const auto last=original.symbols.residue_rank(mark.end);
            for (auto n=first;n<last;++n) result.cellMarks.push_back({target(n),target(n)+1,mark.color});
        }
    }
    std::vector<SequenceId> ids;for(const auto& row:rows_)ids.push_back(row.id);
    Document result;result.restore_session(std::move(records),ids,nextSequenceId_,groups_,nextGroupId_,translation_);return result;
}
void Document::erase_rows(const std::vector<SequenceId>& ids) {
    if (ids.empty()) return;
    std::unordered_set<SequenceId> selected(ids.begin(), ids.end());
    for (const auto id : selected) (void)sequence(id); // Reject stale IDs before mutation.
    Command command;
    command.cost = sizeof(Command);
    std::size_t end = rows_.size();
    while (end != 0) {
        if (!selected.contains(rows_[end - 1].id)) { --end; continue; }
        const auto finish = end;
        while (end && selected.contains(rows_[end - 1].id)) --end;
        const auto count = finish - end;
        command.cost += sizeof(RowSplice);
        for (std::size_t i = end; i < finish; ++i)
            command.cost += sizeof(Sequence) + rows_[i].name.size() + rows_[i].symbols.size() +
                trace_storage_bytes(rows_[i].trace)+protein_storage_bytes(rows_[i].protein)+rows_[i].cellMarks.size()*sizeof(CellRange);
        command.edits.emplace_back(RowSplice{end, count, 0, {}, {}});
    }
    execute(std::move(command));
}
void Document::collapse_identical(const std::vector<CollapseGroup>& clusters){
    if(clusters.empty())return;
    Command command;command.cost=sizeof(Command);
    std::unordered_map<SequenceId,const Sequence*> byId;for(const auto& row:rows_)byId.emplace(row.id,&row);
    std::unordered_set<SequenceId> seen,removed;
    for(const auto& cluster:clusters){
        if(cluster.members.size()<2||std::find(cluster.members.begin(),cluster.members.end(),cluster.representative)==cluster.members.end())throw std::invalid_argument("A duplicate set needs at least two rows and a representative from that set.");
        const auto found=byId.find(cluster.representative);if(found==byId.end())throw std::invalid_argument("Unknown representative sequence.");const auto& representative=*found->second;
        validate_name(cluster.name);
        for(auto id:cluster.members){const auto it=byId.find(id);if(it==byId.end()||!seen.insert(id).second)throw std::invalid_argument("Duplicate sets must contain distinct existing sequences.");
            if(!identical_ignoring_gaps(*this,representative,*it->second))throw std::invalid_argument("Collapsed sequences must have the same type and identical complete ungapped symbols, ignoring case.");
            if(id!=cluster.representative)removed.insert(id);
        }
        if(representative.name!=cluster.name){command.cost+=sizeof(NamePatch)+representative.name.size()+cluster.name.size();command.edits.emplace_back(NamePatch{cluster.representative,representative.name,cluster.name});}
    }
    std::size_t end=rows_.size();
    while(end){if(!removed.contains(rows_[end-1].id)){--end;continue;}const auto finish=end;while(end&&removed.contains(rows_[end-1].id))--end;
        command.cost+=sizeof(RowSplice);for(std::size_t i=end;i<finish;++i)command.cost+=sizeof(Sequence)+rows_[i].name.size()+rows_[i].symbols.size()+trace_storage_bytes(rows_[i].trace)+protein_storage_bytes(rows_[i].protein)+rows_[i].cellMarks.size()*sizeof(CellRange);
        command.edits.emplace_back(RowSplice{end,finish-end,0,{},{}});
    }
    execute(std::move(command));
}
void Document::replace(SequenceId id, std::size_t start, std::size_t count,
                       std::string_view replacement) {
    replace_many({{id,start,count,std::string(replacement),{}}});
}
void Document::mark_cells(SequenceId id,std::vector<CellRange> ranges) {
    auto& row=mutable_sequence(id);
    for(auto& range:ranges)range.end=std::min(range.end,row.symbols.size());
    merge_cell_ranges(ranges);
    auto& marks=row.cellMarks;
    std::vector<CellRange> combined=ranges;
    std::size_t i=0;
    for (const auto& old:marks) {
        while (i<ranges.size() && ranges[i].end<=old.start) ++i;
        auto start=old.start;
        for (auto j=i;j<ranges.size() && ranges[j].start<old.end;++j) {
            if (start<ranges[j].start) combined.push_back({start,ranges[j].start,old.color});
            start=std::max(start,ranges[j].end);
        }
        if (start<old.end) combined.push_back({start,old.end,old.color});
    }
    merge_cell_ranges(combined);
    marks=std::move(combined);
}
void Document::unmark_cells(SequenceId id,CellRange removed) {
    auto& marks=mutable_sequence(id).cellMarks;
    if(removed.start>=removed.end||marks.empty())return;
    std::vector<CellRange> kept;
    kept.reserve(marks.size());
    for(const auto range:marks){
        if(range.end<=removed.start||range.start>=removed.end)kept.push_back(range);
        else {
            if(range.start<removed.start)kept.push_back({range.start,removed.start,range.color});
            if(range.end>removed.end)kept.push_back({removed.end,range.end,range.color});
        }
    }
    marks=std::move(kept);
}
void Document::clear_cell_marks() {
    for(auto& row:rows_)row.cellMarks.clear();
    for(auto* history:{&undo_,&redo_})for(auto& command:*history)for(auto& edit:command.edits){
        if(auto* patch=std::get_if<TextPatch>(&edit)){
            command.cost-=patch->parkedMarks.size()*sizeof(CellRange);
            patch->parkedMarks.clear();
        }else if(auto* mark=std::get_if<MarksPatch>(&edit)){
            mark->other.clear();
        }else if(auto* splice=std::get_if<RowSplice>(&edit)){
            for(auto* buffer:{&splice->removed,&splice->inserted})for(auto& row:*buffer)row.cellMarks.clear();
        }
    }
}
void Document::replace_many(const std::vector<Replacement>& edits,std::optional<ColumnRange> erasedColumns) {
    if (!partitions_.empty() && !edits.empty()) {
        auto localEdits=edits;
        const auto id=*partition_for_edit(edits.front().start,edits.front().count);
        const auto range=partition_range(id);
        for (auto& edit : localEdits) {
            if (partition_for_edit(edit.start,edit.count)!=id)
                throw std::invalid_argument("Select cells within one partition for this edit.");
            edit.start-=range.start;
        }
        if (erasedColumns) {
            erasedColumns->start-=range.start;
            edit_partition(id,[&](Document& doc){doc.replace_many(localEdits,erasedColumns);},false);
        } else {
            std::vector<SequenceId> ids;
            for (const auto& edit:localEdits) ids.push_back(edit.id);
            auto local=slice_columns(range,partition_translation(id),&ids);
            local.replace_many(localEdits);
            apply_partition(id,local,true);
        }
        return;
    }
    Command command; command.cost = sizeof(Command);
    std::size_t planned=0;
    for(const auto& edit:edits){
        const auto& row=sequence(edit.id);
        if(edit.start>row.symbols.size()||edit.count>row.symbols.size()-edit.start)throw std::out_of_range("Edit range outside sequence.");
        account_bulk_memory(planned,edit.count,2);account_bulk_memory(planned,edit.text.size(),2);
        if(edit.transfers)account_bulk_memory(planned,edit.transfers->size(),sizeof(CellTransfer));
        if(edit.text.size()>edit.count){
            const auto retained=row.symbols.size()-edit.count;
            if(edit.text.size()>std::numeric_limits<std::size_t>::max()-retained)throw std::length_error("Edited row exceeds storage limits.");
            account_bulk_memory(planned,retained+edit.text.size(),2);
        }
        if(row.trace||row.protein||edit.trace||edit.protein){account_bulk_memory(planned,row.symbols.size(),4);account_bulk_memory(planned,edit.text.size(),4);}
    }
    std::unordered_set<SequenceId> seen;
    for (const auto& edit : edits) {
        const auto& row = sequence(edit.id);
        if (!seen.insert(edit.id).second) throw std::invalid_argument("A row occurs twice in this edit.");
        if (edit.start > row.symbols.size() || edit.count > row.symbols.size() - edit.start)
            throw std::out_of_range("Edit range outside sequence.");
        auto after = normalize_symbols(edit.text,row.kind);
        auto before = row.symbols.text().substr(edit.start, edit.count);
        auto trace=row.traceSpans.empty() ? (edit.trace ? *edit.trace : edited_trace(row,edit.start,edit.count,after)) : nullptr;
        if (!row.traceSpans.empty()) {
            auto spans=edited_trace_spans(row,edit,after);
            if (spans!=row.traceSpans) {
                for (const auto& span : spans) command.cost+=sizeof(TraceSpan)+trace_storage_bytes(span.link);
                command.edits.emplace_back(SpanPatch{row.id,std::move(spans)});
            }
        }
        auto protein=edit.protein?*edit.protein:row.protein;
        if(!protein&&row.representation!=RowRepresentation::AlignedSymbols)throw std::invalid_argument("Missing protein layout.");
        // Ordinary rows have no structural layout to validate. Avoid building
        // full-row temporary copies for every small edit in a genomic sequence.
        if(edit.trace||protein){
            Sequence check{row.id,row.name,SequenceBuffer(row.symbols.text().substr(0,edit.start)+after+row.symbols.text().substr(edit.start+edit.count),row.kind),row.kind,trace,row.representation,row.groupId,protein};
            if(edit.trace)validate_trace(check);
            if(protein)validate_protein_layout(check);
        }
        if(protein&&row.protein&&*protein==*row.protein)protein=row.protein;
        if (before == after && trace==row.trace && protein==row.protein &&
            (!edit.transfers||row.cellMarks.empty())) continue;
        command.cost += sizeof(TextPatch) + before.size() + after.size();
        if(edit.transfers)command.cost+=edit.transfers->size()*sizeof(CellTransfer);
        if(protein!=row.protein)command.cost+=protein_storage_bytes(protein)+protein_storage_bytes(row.protein);
        if(trace!=row.trace){
            for(const auto& link:{trace,row.trace})if(link)
                command.cost+=sizeof(TraceLink)+link->callEdits.size()*sizeof(CallEdit)+(link->originalCalls.size()+link->inferredPeaks.size()+link->adjustedPeaks.size())*sizeof(std::int32_t);
        }
        command.edits.emplace_back(TextPatch{edit.id, edit.start, std::move(before), std::move(after),
            row.trace,std::move(trace),row.protein,std::move(protein),edit.transfers});
    }
    if(erasedColumns&&!translation_.regions.empty()){
        const auto start=erasedColumns->start,width=erasedColumns->width;
        if(!width||start>columns()||width>columns()-start)throw std::invalid_argument("Invalid column deletion.");
        for(const auto& row:rows_)if(row.symbols.size()>start){auto it=std::find_if(edits.begin(),edits.end(),[&](const auto& e){return e.id==row.id;});if(it==edits.end()||it->start!=start||it->count!=std::min(width,row.symbols.size()-start)||!it->text.empty())throw std::invalid_argument("Column deletion must cover every row.");}
        auto settings=translation_;settings.regions.clear();const auto end=start+width;
        for(const auto& r:translation_.regions){const auto finish=r.start+r.width;
            if(r.start<start){const auto length=std::min(finish,start)-r.start;if(length)settings.regions.push_back({r.start,length,r.phase});}
            if(finish>end){const auto begin=std::max(r.start,end);const auto phase=r.phase?static_cast<unsigned>((r.phase-1+begin-r.start)%3+1):0;settings.regions.push_back({begin-width,finish-begin,phase});}}
        validate_translation_settings(settings);if(settings!=translation_){command.cost+=sizeof(TranslationPatch)+(settings.regions.size()+translation_.regions.size())*sizeof(CodingRegion);command.edits.emplace_back(TranslationPatch{std::move(settings)});}
    }
    if (!command.edits.empty()) execute(std::move(command));
}
void Document::erase_columns(std::size_t start,std::size_t width){if(!width||start>columns()||width>columns()-start)throw std::out_of_range("Columns outside alignment.");if (const auto id=partition_for_edit(start,width)) { const auto local=start-partition_range(*id).start; edit_partition(*id,[&](Document& doc){doc.erase_columns(local,width);},false);return; }std::vector<Replacement> edits;for(const auto& row:rows_)if(start<row.symbols.size())edits.push_back({row.id,start,std::min(width,row.symbols.size()-start),""});replace_many(edits,ColumnRange{start,width});}
std::int64_t Document::adjacent_gap_distance(const std::vector<SequenceId>& ids, std::size_t start,
                            std::size_t width, std::int64_t requested) const {
    const auto columnsCount = columns();
    if (!width || start > columnsCount || width > columnsCount - start)
        throw std::out_of_range("Fragment outside alignment.");
    if (ids.empty() || requested == 0) return 0;
    const auto partition=partition_for_edit(start,width);
    const auto bounds=partition?partition_range(*partition):ColumnRange{0,columnsCount};
    const bool left = requested < 0;
    const auto magnitude = left ? static_cast<std::uint64_t>(-(requested + 1)) + 1
                                : static_cast<std::uint64_t>(requested);
    auto distance = std::min<std::size_t>(left ? start-bounds.start : bounds.start+bounds.width-start-width, magnitude);
    for (const auto id : ids) {
        const auto& text = sequence(id).symbols.text();
        std::size_t available = 0;
        while (available < distance) {
            const auto c = left ? start - available - 1 : start + width + available;
            if(c<text.size()&&text[c]!='~')break;
            ++available;
        }
        distance = available;
    }
    return left ? -static_cast<std::int64_t>(distance) : static_cast<std::int64_t>(distance);
}
std::int64_t Document::slide_distance(const std::vector<SequenceId>& ids, std::size_t start,
                                    std::size_t width, std::int64_t requested) const {
    const auto span = columns();
    if (!width || start > span || width > span - start) throw std::out_of_range("Fragment outside alignment.");
    std::unordered_set<SequenceId> seen;
    for (auto id : ids) {
        (void)sequence(id);
        if (!seen.insert(id).second) throw std::invalid_argument("Duplicate row in fragment.");
    }
    if (ids.empty() || !requested) return 0;
    std::size_t left=0;
    if (const auto id=partition_for_edit(start,width)) {
        const auto range=partition_range(*id);
        left=range.start;
    }
    if (requested > 0) {
        const auto distance = static_cast<std::uint64_t>(requested);
        if (distance > std::string{}.max_size() - span) throw std::length_error("Slide exceeds sequence storage limit.");
        return requested; // No right boundary: the alignment grows if open gaps run out.
    }
    const auto magnitude = static_cast<std::uint64_t>(-(requested + 1)) + 1;
    auto distance = std::min<std::size_t>(start-left, magnitude);
    for (auto id : ids) {
        const auto& text = sequence(id).symbols.text();
        std::size_t available = start > text.size() ? start - text.size() : 0;
        for (auto c = std::min(start, text.size()); c>left && available < distance; --c)
            if (text[c-1] == '~') ++available;
        distance = std::min(distance, available);
    }
    return -static_cast<std::int64_t>(distance);
}
std::int64_t Document::slide(const std::vector<SequenceId>& ids, std::size_t start,
                            std::size_t width, std::int64_t requested,bool rigidTail) {
    const auto moved = slide_distance(ids, start, width, requested);
    if (moved && !partitions_.empty()) {
        const auto id=*partition_for_edit(start,width);
        const auto range=partition_range(id);
        auto local=slice_columns(range,partition_translation(id),&ids);
        local.slide(ids,start-range.start,width,moved,rigidTail);
        if (!local.undo_.empty()) {
            const auto localStart=start-range.start;
            const auto target=moved<0 ? localStart-static_cast<std::size_t>(-moved) :
                localStart+static_cast<std::size_t>(moved);
            local.undo_.back().undoLocation=ResidueLocation{ids.front(),localStart,width};
            local.undo_.back().redoLocation=ResidueLocation{ids.front(),target,width};
        }
        apply_partition(id,local,true);
        return moved;
    }
    if (!moved) return 0;
    const auto distance = static_cast<std::size_t>(moved < 0 ? -moved : moved);
    std::vector<Replacement> patches;
    std::size_t mapBytes=0;
    for (auto id : ids) {
        const auto& row=sequence(id);
        const auto& text = row.symbols.text();
        const auto movingWidth=rigidTail && text.size()>start+width?text.size()-start:width;
        std::string block = start < text.size() ? text.substr(start, movingWidth) : std::string{};
        const auto blockLength=block.size();
        block.resize(movingWidth, '~');
        auto transfers=std::make_shared<std::vector<CellTransfer>>();
        if (moved > 0) {
            const auto begin = std::min(start, text.size());
            auto end = std::min(start + movingWidth, text.size());
            std::string after(start - begin + distance, '~');
            retain_cells(*transfers,start-begin,after.size(),blockLength);
            after += block;
            std::size_t remaining = distance;
            while (end < text.size() && remaining) {
                const auto c = text[end];
                if (c == '~') --remaining;
                else {retain_cells(*transfers,end-begin,after.size());after+=c;}
                ++end;
            }
            patches.push_back({id, begin, end - begin, std::move(after),{},{},transfers});
        } else {
            // Delete the nearest external open gaps from the prefix, pushing
            // every intervening residue/dash left. Internal block gaps stay intact.
            auto begin = start; std::size_t remaining = distance;
            while (remaining) { --begin; if (begin >= text.size() || text[begin] == '~') --remaining; }
            const auto existingStart = std::min(begin, text.size());
            const auto existingEnd = std::min(start + movingWidth, text.size());
            std::string after(begin-existingStart,'~');
            for (auto c = begin; c < std::min(start,text.size()); ++c) {
                if(text[c]=='~')continue;
                retain_cells(*transfers,c-existingStart,after.size());
                after+=text[c];
            }
            retain_cells(*transfers,start-existingStart,after.size(),blockLength);
            after += block; after.append(distance, '~');
            patches.push_back({id, existingStart, existingEnd - existingStart, std::move(after),{},{},transfers});
        }
        account_bulk_memory(mapBytes,transfers->size(),sizeof(CellTransfer));
    }
    replace_many(patches); return moved;
}
void Document::fill_fragment(const std::vector<SequenceId>& ids, std::size_t start,
                            std::size_t width, char symbol) {
    if (!width || start > columns() || width > columns() - start)
        throw std::out_of_range("Fragment outside alignment.");
    if (symbol != 'N' && symbol != '~' && symbol != '-') throw std::invalid_argument("Invalid fragment fill.");
    std::size_t planned=0;
    for(const auto id:ids){const auto length=sequence(id).symbols.size(),begin=std::min(start,length);
        account_bulk_memory(planned,start-begin,2);account_bulk_memory(planned,width,2);account_bulk_memory(planned,std::min(start+width,length)-begin,2);}
    std::vector<Replacement> patches;
    for (const auto id : ids) {
        const auto length = sequence(id).symbols.size();
        const auto begin = std::min(start, length);
        std::string after(start - begin, '~'); after.append(width, symbol);
        patches.push_back({id, begin, std::min(start + width, length) - begin, std::move(after)});
    }
    replace_many(patches);
}
void Document::lock_fragment(const std::vector<SequenceId>& ids,std::size_t start,std::size_t width){set_fragment_gap_lock(ids,start,width,true);}
void Document::unlock_fragment(const std::vector<SequenceId>& ids,std::size_t start,std::size_t width){set_fragment_gap_lock(ids,start,width,false);}
void Document::set_fragment_gap_lock(const std::vector<SequenceId>& ids,std::size_t start,std::size_t width,bool locked){
    if(!width||start>columns()||width>columns()-start)throw std::out_of_range("Fragment outside alignment.");
    std::size_t planned=0;
    for(auto id:ids){const auto& text=sequence(id).symbols.text();if(start<text.size()){
        const auto part=std::string_view(text).substr(start,width);if(part.find(locked?'~':'-')!=std::string_view::npos)account_bulk_memory(planned,part.size(),4);}}
    std::vector<Replacement> edits;
    for(auto id:ids){const auto& text=sequence(id).symbols.text();if(start>=text.size())continue;
        if(std::string_view(text).substr(start,width).find(locked?'~':'-')==std::string_view::npos)continue;
        auto after=text.substr(start,width);const auto count=after.size();for(char& symbol:after)if(symbol==(locked?'~':'-'))symbol=locked?'-':'~';
        edits.push_back({id,start,count,std::move(after)});
    }replace_many(edits);
}
void Document::set_all_gaps_locked(bool locked) {
    std::vector<SequenceId> ids;
    for (const auto& row:rows_) if (row.kind!=RowKind::Mask) ids.push_back(row.id);
    if (ids.empty()) return;
    const auto op=locked?Transform::LockGaps:Transform::UnlockGaps;
    if (partitions_.empty()) { transform(ids,op);return; }
    auto draft=subset([&]{
        std::vector<SequenceId> all;
        for (const auto& row:rows_) all.push_back(row.id);
        return all;
    }());
    for (const auto& part:partitions_) {
        draft.set_edit_partition_scope(part.id);
        draft.transform(ids,op);
    }
    adopt_partition_layout(draft);
}
void Document::edit_gaps(const std::vector<SequenceId>& ids, std::size_t column, bool insert) {
    if (column > columns()) throw std::out_of_range("Gap position outside alignment.");
    std::size_t planned=0;
    for(auto id:ids){const auto& row=sequence(id);if(insert){account_bulk_memory(planned,column-std::min(column,row.symbols.size())+1,2);account_bulk_memory(planned,row.symbols.size(),2);}}
    std::vector<Replacement> patches;
    for (const auto id : ids) {
        const auto& row=sequence(id);const auto& text = row.symbols.text();
        if (insert) {
            const auto begin = std::min(column, text.size());
            patches.push_back({id, begin, 0, std::string(column - begin + 1, '~')});
        } else if (column < text.size() && text[column] == '~') {
            patches.push_back({id, column, 1, ""});
        }
    }
    replace_many(patches);
}
void Document::transform(const std::vector<SequenceId>& ids, Transform operation) {
    if (!partitions_.empty()) {
        if (!editPartitionScope_) throw std::invalid_argument("Choose a partition to edit.");
        edit_partition(*editPartitionScope_,[&](Document& doc){doc.transform(ids,operation);},
                       operation!=Transform::Unalign && operation!=Transform::Degap);
        return;
    }
    std::unordered_set<SequenceId> selected(ids.begin(),ids.end());
    if(selected.size()!=ids.size())throw std::invalid_argument("A row occurs twice in this edit.");
    std::vector<const Sequence*> targets;targets.reserve(ids.size());std::size_t planned=0,found=0;
    for(const auto& row:rows_)if(selected.contains(row.id)){
        ++found;const auto& text=row.symbols.text();bool changes=true;
        switch(operation){
        case Transform::LockGaps:changes=text.find('~')!=std::string::npos;break;
        case Transform::UnlockGaps:changes=text.find('-')!=std::string::npos;break;
        case Transform::Degap:changes=text.find('~')!=std::string::npos;break;
        case Transform::Unalign:changes=text.find_first_of("~-")!=std::string::npos;break;
        case Transform::Uppercase:changes=std::any_of(text.begin(),text.end(),[](char c){return c>='a'&&c<='z';});break;
        case Transform::Lowercase:changes=std::any_of(text.begin(),text.end(),[](char c){return c>='A'&&c<='Z';});break;
        case Transform::ReverseComplement:changes=row.kind==RowKind::Nucleotide;break;
        }
        if(changes){account_bulk_memory(planned,text.size(),row.trace||row.protein?12:4);targets.push_back(&row);}
    }
    if(found!=selected.size())throw std::out_of_range("Unknown sequence ID.");
    std::vector<Replacement> patches;
    for (const auto* target : targets) {
        const auto& row=*target;const auto id=row.id;
        if(operation==Transform::ReverseComplement&&row.kind!=RowKind::Nucleotide)continue;
        const auto& text = row.symbols.text();
        auto after = text;
        const bool rna = text.find_first_of("Uu") != std::string::npos && text.find_first_of("Tt") == std::string::npos;
        std::shared_ptr<std::vector<CellTransfer>> transfers;
        if (operation == Transform::Degap || operation == Transform::Unalign){
            transfers=std::make_shared<std::vector<CellTransfer>>();
            after.clear();
            for(std::size_t c=0;c<text.size();++c){
                if(operation==Transform::Degap?text[c]=='~':is_gap(text[c]))continue;
                retain_cells(*transfers,c,after.size());
                after+=text[c];
            }
            account_bulk_memory(planned,transfers->size(),sizeof(CellTransfer));
        }
        else {
            for (auto& c : after) {
                const bool lower = c >= 'a' && c <= 'z';
                const auto upper = lower ? static_cast<char>(c - 'a' + 'A') : c;
                switch (operation) {
                case Transform::LockGaps: if (c == '~') c = '-'; break;
                case Transform::UnlockGaps: if (c == '-') c = '~'; break;
                case Transform::Uppercase: c = upper; break;
                case Transform::Lowercase: if (c >= 'A' && c <= 'Z') c = static_cast<char>(c - 'A' + 'a'); break;
                case Transform::ReverseComplement: {
                    const std::string_view bases = "ACGTURYSWKMBDHVN";
                    const std::string_view complement = "TGCAAYRSWMKVHDBN";
                    const auto index = bases.find(upper);
                    if (index != std::string_view::npos) {
                        c = rna && upper == 'A' ? 'U' : complement[index];
                        if (lower) c = static_cast<char>(c - 'A' + 'a');
                    }
                    break;
                }
                default: break;
                }
            }
            if (operation == Transform::ReverseComplement){
                std::reverse(after.begin(), after.end());
                if(after!=text||!row.cellMarks.empty()){
                    transfers=std::make_shared<std::vector<CellTransfer>>();
                    if(!text.empty())transfers->push_back({0,0,text.size(),true});
                }
            }
        }
        Replacement patch{id,0,text.size(),std::move(after),{}};
        patch.transfers=std::move(transfers);
        if(operation==Transform::ReverseComplement&&row.trace)patch.trace=reversed_trace(row.trace);
        patches.push_back(std::move(patch));
    }
    replace_many(patches);
}
void Document::minimize() {
    if (!partitions_.empty()) {
        if (!editPartitionScope_) throw std::invalid_argument("Choose a partition to minimize.");
        edit_partition(*editPartitionScope_,[](Document& doc){doc.minimize();},false);
        return;
    }
    std::size_t planned=0;account_bulk_memory(planned,columns()/8+1);
    const auto width=columns();std::vector<bool> keep(width,false);
    for(const auto& row:rows_){for(std::size_t c=0;c<row.symbols.size();++c)if(!is_gap(row.symbols.text()[c]))keep[c]=true;
        // Structural codon cells travel with their amino-acid tokens.
        if(row.protein)for(const auto& span:row.protein->spans)for(auto c=span.first();c<=span.last();++c)keep[c]=true;}
    const auto retained=static_cast<std::size_t>(std::count(keep.begin(),keep.end(),true));if(retained==width)return;
    account_bulk_memory(planned,width,sizeof(std::size_t));for(const auto& row:rows_)account_bulk_memory(planned,row.symbols.size(),3);
    std::vector<std::size_t> mapped(width);
    auto transfers=std::make_shared<std::vector<CellTransfer>>();
    std::size_t next=0;
    for(std::size_t c=0;c<width;++c){
        mapped[c]=next;
        if(keep[c])retain_cells(*transfers,c,next++);
    }
    account_bulk_memory(planned,transfers->size(),sizeof(CellTransfer));
    auto settings=translation_;settings.regions.clear();
    for(const auto& r:translation_.regions)for(auto c=r.start;c<std::min(width,r.start+r.width);++c)if(keep[c]){
        const auto phase=r.phase?static_cast<unsigned>((r.phase-1+c-r.start)%3+1):0;
        if(!settings.regions.empty()){auto& last=settings.regions.back();const auto expected=last.phase?static_cast<unsigned>((last.phase-1+last.width)%3+1):0;if(last.start+last.width==mapped[c]&&expected==phase){++last.width;continue;}}
        settings.regions.push_back({mapped[c],1,phase});}
    validate_translation_settings(settings);Command command;
    command.cost=sizeof(Command)+transfers->size()*sizeof(CellTransfer);
    for(const auto& row:rows_){std::string after;for(std::size_t c=0;c<row.symbols.size();++c)if(keep[c])after+=row.symbols.text()[c];auto layout=row.protein;
        if (!row.traceSpans.empty()) {
            std::vector<TraceSpan> spans;
            for (const auto& span : row.traceSpans) {
                const auto begin=mapped[span.start];
                const auto end=span.start+span.width==width?retained:mapped[span.start+span.width];
                if (begin<end) spans.push_back({begin,end-begin,span.link});
            }
            if (spans!=row.traceSpans) command.edits.emplace_back(SpanPatch{row.id,std::move(spans)});
        }
        if(after!=row.symbols.text()){command.cost+=sizeof(TextPatch)+after.size()+row.symbols.size();command.edits.emplace_back(TextPatch{row.id,0,row.symbols.text(),std::move(after),row.trace,row.trace,row.protein,layout,transfers});}}
    if(settings!=translation_){command.cost+=sizeof(TranslationPatch)+(settings.regions.size()+translation_.regions.size())*sizeof(CodingRegion);command.edits.emplace_back(TranslationPatch{std::move(settings)});}
    if(!command.edits.empty())execute(std::move(command));
}
void Document::flush(char gap) {
    if (gap != '-' && gap != '~') throw std::invalid_argument("Flush requires '-' or '~'.");
    if (!partitions_.empty()) {
        if (!editPartitionScope_) throw std::invalid_argument("Choose a partition to flush.");
        return; // Partition rows are always padded to the partition widths.
    }
    const auto width = columns();
    std::size_t planned=0;
    for(const auto& row:rows_)if(row.symbols.size()<width){account_bulk_memory(planned,width,2);account_bulk_memory(planned,width-row.symbols.size());}
    Command command;
    command.cost = sizeof(Command);
    for (const auto& row : rows_) {
        if (row.symbols.size() == width) continue;
        std::string padding(width - row.symbols.size(), gap);
        command.cost += sizeof(TextPatch) + padding.size();
        command.edits.emplace_back(TextPatch{row.id, row.symbols.size(), {}, std::move(padding),row.trace,row.trace,row.protein,row.protein});
    }
    if (!command.edits.empty()) execute(std::move(command));
}
void Document::account_bulk_memory(std::size_t& total,std::size_t bytes,std::size_t copies) const {
    if(total>bulkEditMemoryLimit_||(copies&&(bytes>(bulkEditMemoryLimit_-total)/copies)))
        throw std::length_error("This edit exceeds the "+std::to_string(bulkEditMemoryLimit_/(1024*1024))+" MiB additional working-memory limit. Select fewer sequences or use a shorter alignment. No sequence changes were made.");
    total+=bytes*copies;
}
void Document::set_kind(const std::vector<SequenceId>& ids,RowKind kind){
    if(kind!=RowKind::Nucleotide&&kind!=RowKind::Protein&&kind!=RowKind::Mask)throw std::invalid_argument("Choose nucleotide, protein or mask.");
    Command command;command.cost=sizeof(Command);std::unordered_set<SequenceId> seen;
    for(auto id:ids){const auto& row=sequence(id);if(!seen.insert(id).second)throw std::invalid_argument("Repeated row in type change.");
        if(row.kind==kind)continue;
        if((row.trace||!row.traceSpans.empty())&&kind!=RowKind::Nucleotide)throw std::invalid_argument("Trace-linked sequences must remain nucleotide sequences.");
        if(!std::all_of(row.symbols.text().begin(),row.symbols.text().end(),[&](char c){return is_row_symbol(c,kind);}))
            throw std::invalid_argument("Sequence '"+row.name+"' contains symbols incompatible with the chosen type.");
        command.edits.emplace_back(KindPatch{id,row.kind,kind,row.protein,kind==RowKind::Protein?row.protein:nullptr});command.cost+=sizeof(KindPatch);
    }
    if(!command.edits.empty())execute(std::move(command));
}
void Document::rename(const std::vector<std::pair<SequenceId, std::string>>& names) {
    Command command;
    command.cost = sizeof(Command);
    std::unordered_set<SequenceId> seen;
    for (const auto& [id, name] : names) {
        const auto& row = sequence(id);
        validate_name(name);
        if (!seen.insert(id).second) throw std::invalid_argument("A sequence occurs twice in this rename operation.");
        if (row.name == name) continue;
        command.cost += sizeof(NamePatch) + row.name.size() + name.size();
        command.edits.emplace_back(NamePatch{id, row.name, name});
    }
    if (!command.edits.empty()) execute(std::move(command));
}
Document::MarkUpdate Document::prepare_marks(TextPatch& patch,const Sequence& row,bool forward) {
    MarkUpdate result{&patch,patch.parkedMarks,{}};
    const auto start=patch.start;
    const auto removed=forward?patch.before.size():patch.after.size();
    const auto inserted=forward?patch.after.size():patch.before.size();
    const auto end=start+removed;
    const auto from=[&](const CellTransfer& transfer){return forward?transfer.before:transfer.after;};
    const auto to=[&](const CellTransfer& transfer){return forward?transfer.after:transfer.before;};
    const std::span<const CellTransfer> transfers=patch.transfers?std::span(*patch.transfers):std::span<const CellTransfer>{};
    for(const auto& mark:row.cellMarks){
        if(mark.start<start)result.live.push_back({mark.start,std::min(mark.end,start),mark.color});
        if(mark.end>end)result.live.push_back({std::max(mark.start,end)-removed+inserted,mark.end-removed+inserted,mark.color});
        auto first=std::max(start,mark.start);
        const auto finish=std::min(end,mark.end);
        if(first>=finish)continue;
        auto transfer=std::lower_bound(transfers.begin(),transfers.end(),first-start,
            [&](const CellTransfer& entry,std::size_t position){return from(entry)+entry.length<=position;});
        for(;transfer!=transfers.end()&&start+from(*transfer)<finish;++transfer){
            const auto source=start+from(*transfer);
            const auto target=start+to(*transfer);
            const auto a=std::max(first,source),b=std::min(finish,source+transfer->length);
            if(first<a)result.parked.push_back({first,a,mark.color});
            if(transfer->reverse)result.live.push_back({target+transfer->length-(b-source),target+transfer->length-(a-source),mark.color});
            else result.live.push_back({target+(a-source),target+(b-source),mark.color});
            first=b;
        }
        if(first<finish)result.parked.push_back({first,finish,mark.color});
    }
    merge_cell_ranges(result.live);
    return result;
}
Document::PreparedEdit Document::prepare(Command& command, bool forward) {
    // All allocations that can affect row/sequence storage are attempted before
    // applying the command. Reserve may change capacity, not document content.
    std::size_t requiredRows = rows_.size();
    std::size_t markBytes=0;
    PreparedEdit prepared;
    std::unordered_set<SequenceId> explicitMarks;
    for (const auto& edit : command.edits)
        if (const auto* marks=std::get_if<MarksPatch>(&edit)) explicitMarks.insert(marks->id);
    for (auto& edit : command.edits) {
        if (std::holds_alternative<TranslationPatch>(edit) || std::holds_alternative<PartitionPatch>(edit) ||
            std::holds_alternative<SpanPatch>(edit) || std::holds_alternative<MarksPatch>(edit)) {
        } else if (auto* p = std::get_if<TextPatch>(&edit)) {
            auto& row = mutable_sequence(p->id);
            auto& text = row.symbols;
            const auto& outgoing = forward ? p->before : p->after;
            const auto& incoming = forward ? p->after : p->before;
            if (outgoing.size() > text.size()) throw std::logic_error("Invalid history patch.");
            text.reserve(text.size() - outgoing.size() + incoming.size());
            if(!explicitMarks.contains(p->id)&&(p->transfers||outgoing.size()!=incoming.size())&&
               (!row.cellMarks.empty()||!p->parkedMarks.empty())){
                auto update=prepare_marks(*p,row,forward);
                account_bulk_memory(markBytes,update.live.size()+update.parked.size(),sizeof(CellRange));
                prepared.marks.push_back(std::move(update));
            }
        } else if (auto* name = std::get_if<NamePatch>(&edit)) {
            mutable_sequence(name->id).name.reserve((forward ? name->after : name->before).size());
        } else if (auto* kind=std::get_if<KindPatch>(&edit)) {
            (void)sequence(kind->id);
        } else if (auto* groups=std::get_if<GroupPatch>(&edit)) {
            for(const auto& a:groups->assignments)(void)sequence(a.id);
        } else if (auto* order=std::get_if<RowOrder>(&edit)) {
            if(order->count!=rows_.size())throw std::logic_error("Invalid row order history.");
        } else {
            auto& splice = std::get<RowSplice>(edit);
            auto& incoming = forward ? splice.inserted : splice.removed;
            auto& parked = forward ? splice.removed : splice.inserted;
            const auto take = forward ? splice.removeCount : splice.insertCount;
            if(incoming.size()>rows_.max_size()-requiredRows)throw std::length_error("Too many sequence rows.");
            requiredRows += incoming.size(); // Conservative reserve for a multi-splice transaction.
            parked.reserve(take);
        }
    }
    rows_.reserve(requiredRows);
    const bool structural=std::any_of(command.edits.begin(),command.edits.end(),[](const auto& e){return std::holds_alternative<RowSplice>(e)||std::holds_alternative<RowOrder>(e);});
    if(!structural)return prepared;
    RowIndex working=rowIndex_;working.reserve(requiredRows);
    for(const auto& edit:command.edits)if(const auto* splice=std::get_if<RowSplice>(&edit)){
        const auto& incoming=forward?splice->inserted:splice->removed;
        for(const auto& row:incoming)working.try_emplace(row.id,std::numeric_limits<std::size_t>::max());
    }
    prepared.index=std::move(working);
    return prepared;
}
void Document::apply(Command& command, bool forward, PreparedEdit& prepared) {
    auto* preparedIndex=prepared.index?&*prepared.index:nullptr;
    bool indexDirty=false;
    auto reindex=[&]{
        // Every node was allocated by prepare(). These updates cannot allocate.
        for(auto& [id,position]:*preparedIndex){(void)id;position=std::numeric_limits<std::size_t>::max();}
        for(std::size_t i=0;i<rows_.size();++i)preparedIndex->at(rows_[i].id)=i;
        indexDirty=false;
    };
    auto rowFor=[&](SequenceId id)->Sequence&{
        if(!preparedIndex)return mutable_sequence(id);
        if(indexDirty)reindex();
        return rows_[preparedIndex->at(id)];
    };
    auto applyEdit = [&](Edit& edit) {
        if(auto* t=std::get_if<TranslationPatch>(&edit)){std::swap(translation_,t->other);
        } else if (auto* part=std::get_if<PartitionPatch>(&edit)) {
            partitions_.swap(part->other);
            editPartitionScope_.reset();
        } else if (auto* span=std::get_if<SpanPatch>(&edit)) {
            rowFor(span->id).traceSpans.swap(span->other);
        } else if (auto* mark=std::get_if<MarksPatch>(&edit)) {
            rowFor(mark->id).cellMarks.swap(mark->other);
        } else if (auto* p = std::get_if<TextPatch>(&edit)) {
            rowFor(p->id).symbols.replace(p->start,
                forward ? p->before.size() : p->after.size(),
                forward ? std::string_view(p->after) : std::string_view(p->before));
            rowFor(p->id).trace=forward?p->afterTrace:p->beforeTrace;
            rowFor(p->id).protein=forward?p->afterProtein:p->beforeProtein;
        } else if (auto* name = std::get_if<NamePatch>(&edit)) {
            rowFor(name->id).name.assign(forward ? name->after : name->before);
        } else if (auto* kind=std::get_if<KindPatch>(&edit)) {
            rowFor(kind->id).kind=forward?kind->after:kind->before;
            rowFor(kind->id).protein=forward?kind->afterProtein:kind->beforeProtein;
        } else if (auto* groups=std::get_if<GroupPatch>(&edit)) {
            groups_.swap(groups->other);nextGroupId_=std::max(nextGroupId_,groups->next);
            // group_patch emits assignments in source row order. History restores
            // that order before this edit, including composite insert commands.
            auto at=groups->assignments.begin();
            for(auto& row:rows_)if(at!=groups->assignments.end()&&at->id==row.id){row.groupId=forward?at->after:at->before;++at;}
        } else if (auto* order=std::get_if<RowOrder>(&edit)) {
            if(forward){for(const auto& [a,b]:order->swaps)std::swap(rows_[a],rows_[b]);}
            else{for(auto i=order->swaps.rbegin();i!=order->swaps.rend();++i)std::swap(rows_[i->first],rows_[i->second]);}
            indexDirty=true;
        } else {
            auto& s = std::get<RowSplice>(edit);
            auto& incoming = forward ? s.inserted : s.removed;
            auto& parked = forward ? s.removed : s.inserted;
            const auto take = forward ? s.removeCount : s.insertCount;
            parked.clear();
            for (std::size_t i = 0; i < take; ++i)
                parked.push_back(std::move(rows_[s.index + i]));
            auto first = rows_.begin() + static_cast<std::ptrdiff_t>(s.index);
            rows_.erase(first, first + static_cast<std::ptrdiff_t>(take));
            rows_.insert(rows_.begin() + static_cast<std::ptrdiff_t>(s.index),
                std::make_move_iterator(incoming.begin()), std::make_move_iterator(incoming.end()));
            incoming.clear();indexDirty=true;
        }
    };
    if (forward) {
        for (auto& edit : command.edits) applyEdit(edit);
    } else {
        for (auto it = command.edits.rbegin(); it != command.edits.rend(); ++it) applyEdit(*it);
    }
    for(auto& update:prepared.marks){
        auto& patch=*update.patch;
        rowFor(patch.id).cellMarks=std::move(update.live);
        command.cost-=patch.parkedMarks.size()*sizeof(CellRange);
        command.cost+=update.parked.size()*sizeof(CellRange);
        patch.parkedMarks=std::move(update.parked);
    }
    if(preparedIndex){
        if(indexDirty)reindex();
        for(auto it=preparedIndex->begin();it!=preparedIndex->end();)
            if(it->second==std::numeric_limits<std::size_t>::max())it=preparedIndex->erase(it);else ++it;
        rowIndex_.swap(*preparedIndex);
    }
    record_content_change(command,contentId_,forward?command.contentAfter:command.contentBefore);
    stateId_ = forward ? command.after : command.before;
    contentId_ = forward ? command.contentAfter : command.contentBefore;
}
void Document::record_content_change(const Command& command,std::uint64_t before,std::uint64_t after) noexcept {
    if(before==after)return;
    ContentChange change;change.before=before;change.after=after;change.full=false;
    change.range.begin=std::numeric_limits<std::size_t>::max();
    for(const auto& edit:command.edits){
        if(const auto* p=std::get_if<TextPatch>(&edit)){
            if(p->before.size()!=p->after.size()){change.full=true;break;}
            change.range.begin=std::min(change.range.begin,p->start);
            change.range.end=std::max(change.range.end,p->start+p->before.size());
        }else if(std::holds_alternative<RowSplice>(edit)||std::holds_alternative<RowOrder>(edit)||std::holds_alternative<KindPatch>(edit)||std::holds_alternative<PartitionPatch>(edit)){change.full=true;break;}
    }
    if(change.range.begin==std::numeric_limits<std::size_t>::max())change.range={};
    contentChanges_[contentChangeNext_]=change;contentChangeNext_=(contentChangeNext_+1)%contentChanges_.size();
    contentChangeCount_=std::min(contentChanges_.size(),contentChangeCount_+1);
}
std::optional<Document::ContentRange> Document::changed_columns_since(std::uint64_t revision) const noexcept {
    if(revision==contentId_)return ContentRange{};
    ContentRange result{std::numeric_limits<std::size_t>::max(),0};auto current=contentId_;
    for(std::size_t n=0;n<contentChangeCount_;++n){
        const auto& change=contentChanges_[(contentChangeNext_+contentChanges_.size()-1-n)%contentChanges_.size()];
        if(change.after!=current||change.full)return {};
        if(change.range.begin!=change.range.end){result.begin=std::min(result.begin,change.range.begin);result.end=std::max(result.end,change.range.end);}
        current=change.before;
        if(current==revision)return result.begin==std::numeric_limits<std::size_t>::max()?ContentRange{}:result;
    }
    return {};
}
void Document::execute(Command command) {
    command.before = stateId_;
    command.after = nextStateId_++;
    command.contentBefore = contentId_;
    const bool contentChanged=std::any_of(command.edits.begin(),command.edits.end(),[](const auto& edit) {return !std::holds_alternative<NamePatch>(edit)&&!std::holds_alternative<GroupPatch>(edit)&&!std::holds_alternative<TranslationPatch>(edit);});
    command.contentAfter = contentChanged ? nextContentId_++ : contentId_;
    undo_.reserve(undo_.size() + 1);
    auto prepared=prepare(command,true);
    apply(command,true,prepared);
    redo_.clear();
    undo_.push_back(std::move(command));
    trim_history();
}
std::optional<Document::ResidueLocation> Document::residue_location(const Command& command,bool forward) {
    if (const auto& location=forward?command.redoLocation:command.undoLocation) return location;
    for(const auto& edit:command.edits)if(const auto* patch=std::get_if<TextPatch>(&edit)){
        const auto& destination=forward?patch->after:patch->before;
        const auto& other=forward?patch->before:patch->after;
        std::size_t prefix=0,suffix=0;
        while(prefix<std::min(destination.size(),other.size())&&destination[prefix]==other[prefix])++prefix;
        while(suffix<std::min(destination.size(),other.size())-prefix&&destination[destination.size()-1-suffix]==other[other.size()-1-suffix])++suffix;
        // Trace-only edits can keep the same base text.
        if(destination==other)return ResidueLocation{patch->id,patch->start,std::max<std::size_t>(1,destination.size())};
        return ResidueLocation{patch->id,patch->start+prefix,std::max<std::size_t>(1,destination.size()-prefix-suffix)};
    }
    return {};
}
std::optional<Document::ResidueLocation> Document::undo_residue_location() const {
    return undo_.empty()?std::nullopt:residue_location(undo_.back(),false);
}
std::optional<Document::ResidueLocation> Document::redo_residue_location() const {
    return redo_.empty()?std::nullopt:residue_location(redo_.back(),true);
}
void Document::undo() {
    if (!can_undo()) return;
    redo_.reserve(redo_.size() + 1);
    auto prepared=prepare(undo_.back(),false);
    apply(undo_.back(),false,prepared);
    redo_.push_back(std::move(undo_.back()));
    undo_.pop_back();
}
void Document::redo() {
    if (!can_redo()) return;
    undo_.reserve(undo_.size() + 1);
    auto prepared=prepare(redo_.back(),true);
    apply(redo_.back(),true,prepared);
    undo_.push_back(std::move(redo_.back()));
    redo_.pop_back();
}
std::size_t Document::history_bytes() const noexcept {
    std::size_t bytes = 0;
    for (const auto& c : undo_) bytes += c.cost;
    for (const auto& c : redo_) bytes += c.cost;
    return bytes;
}
void Document::trim_history() {
    // Retain the newest undo even when one operation exceeds the nominal budget.
    // Budget measures logical payload, not allocator overhead or retained capacity.
    while (undo_.size() > 1 && history_bytes() > historyBudget_) undo_.erase(undo_.begin());
}
void Document::set_history_budget(std::size_t bytes) {
    historyBudget_ = bytes;
    trim_history();
}
} // namespace kleiotide

