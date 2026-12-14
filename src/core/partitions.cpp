#include "core/alignment.hpp"
#include "core/translation.hpp"

#include <algorithm>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <unordered_set>
#include <utility>

namespace kleiotide {
namespace {
std::shared_ptr<const TraceLink> clip_link(const Sequence& row, std::size_t spanStart,
                                         const TraceLink& link, std::size_t begin, std::size_t end) {
    auto result = std::make_shared<TraceLink>(link);
    const auto offset = row.symbols.residue_rank(spanStart);
    const auto first = row.symbols.residue_rank(begin) - offset;
    const auto last = row.symbols.residue_rank(end) - offset;
    const auto clip = [first,last](auto& values) {
        if (!values.empty())
            values = std::decay_t<decltype(values)>(std::next(values.cbegin(), first), std::next(values.cbegin(), last));
    };
    clip(result->originalCalls);
    clip(result->inferredPeaks);
    clip(result->adjustedPeaks);
    clip(result->callEdits);
    return result;
}

std::vector<TraceSpan> all_spans(const Sequence& row) {
    if (row.trace) return {{0,row.symbols.size(),row.trace}};
    return row.traceSpans;
}

void append_range(Record& target, const Sequence& row, Document::ColumnRange range) {
    const auto destination = target.symbols.size();
    const auto end = std::min(row.symbols.size(), range.start + range.width);
    if (range.start < end)
        target.symbols.append(row.symbols.text(), range.start, end-range.start);
    target.symbols.resize(destination + range.width, '~');
    for (const auto& span : all_spans(row)) {
        const auto first = std::max(range.start,span.start);
        const auto last = std::min(range.start + range.width,span.start + span.width);
        if (first >= last) continue;
        const auto link = first==span.start && last==span.start+span.width
            ? span.link : clip_link(row,span.start,*span.link,first,last);
        target.traceSpans.push_back({destination+first-range.start,last-first,link});
    }
    for (const auto& mark : row.cellMarks) {
        const auto first = std::max(mark.start,range.start);
        const auto last = std::min(mark.end,range.start+range.width);
        if (first < last) target.cellMarks.push_back({destination+first-range.start,destination+last-range.start,mark.color});
    }
}

TranslationSettings slice_settings(const TranslationSettings& settings, Document::ColumnRange range) {
    auto result = settings;
    result.frame = static_cast<unsigned>((settings.frame + 2 - range.start%3)%3 + 1);
    result.regions.clear();
    for (const auto& region : settings.regions) {
        const auto first = std::max(region.start,range.start);
        const auto last = std::min(region.start+region.width,range.start+range.width);
        if (first >= last) continue;
        const auto phase = region.phase ? static_cast<unsigned>((region.phase-1+first-region.start)%3+1) : 0;
        result.regions.push_back({first-range.start,last-first,phase});
    }
    return result;
}

PartitionId next_partition(const std::vector<Partition>& parts) {
    PartitionId result = 1;
    for (const auto& part : parts) {
        if (part.id == std::numeric_limits<PartitionId>::max()) throw std::overflow_error("Partition IDs exhausted.");
        result = std::max(result,part.id+1);
    }
    return result;
}

Record row_record(const Sequence& row) {
    return {row.name,{},row.kind,{},row.representation,row.groupId,row.protein};
}
}

std::optional<PartitionId> Document::partition_at(std::size_t column) const noexcept {
    for (const auto& partition : partitions_) {
        if (column < partition.width) return partition.id;
        column -= partition.width;
    }
    return {};
}

Document::ColumnRange Document::partition_range(PartitionId id) const {
    std::size_t start=0;
    for (const auto& partition : partitions_) {
        if (partition.id==id) return {start,partition.width};
        start+=partition.width;
    }
    throw std::out_of_range("Unknown partition.");
}

std::optional<PartitionId> Document::partition_for_edit(std::size_t start, std::size_t width) const {
    if (partitions_.empty()) return {};
    auto id=partition_at(start);
    if (!id && !width && start==columns()) id=partitions_.back().id;
    if (!id) throw std::out_of_range("Edit outside the alignment.");
    const auto range=partition_range(*id);
    if (width>range.width-(start-range.start))
        throw std::invalid_argument("Select cells within one partition for this edit.");
    return id;
}

void Document::validate_partitions(const std::vector<Partition>& parts) const {
    std::unordered_set<PartitionId> ids;
    std::unordered_set<std::string> names;
    std::size_t width=0;
    for (const auto& partition : parts) {
        if (!partition.id || !ids.insert(partition.id).second)
            throw std::invalid_argument("Partition IDs must be unique.");
        if (partition.name.find_first_not_of(" \t")==std::string::npos ||
            partition.name.find_first_of("\r\n\t")!=std::string::npos ||
            partition.name.find('\0')!=std::string::npos || !names.insert(partition.name).second)
            throw std::invalid_argument("Partition names must be unique, nonempty and on one line.");
        if (!partition.width || partition.width>std::string{}.max_size()-width)
            throw std::invalid_argument("Invalid partition width.");
        width+=partition.width;
        validate_translation_settings(partition.translation);
    }
}

void Document::restore_partitions(std::vector<Partition> parts) {
    validate_partitions(parts);
    if (!parts.empty()) {
        std::size_t width=0;
        for (const auto& partition : parts) width+=partition.width;
        for (const auto& row : rows_)
            if (row.symbols.size()!=width || row.trace)
                throw std::invalid_argument("Partition widths do not match padded rows or trace spans.");
    }
    partitions_=std::move(parts);
    editPartitionScope_.reset();
}

Document Document::slice_columns(ColumnRange range, TranslationSettings settings,const std::vector<SequenceId>* selected) const {
    if (range.start>columns() || range.width>columns()-range.start)
        throw std::out_of_range("Columns outside alignment.");
    std::vector<Record> records;
    std::vector<SequenceId> ids;
    const auto add=[&](const Sequence& row) {
        auto record=row_record(row);
        append_range(record,row,range);
        const auto gaps=[&](std::size_t start,std::size_t width) {
            const auto text=std::string_view(record.symbols).substr(start,width);
            return std::all_of(text.begin(),text.end(),is_gap);
        };
        if (record.traceSpans.size()==1 && gaps(0,record.traceSpans.front().start) &&
            gaps(record.traceSpans.front().start+record.traceSpans.front().width,range.width)) {
            record.trace=record.traceSpans.front().link;
            record.traceSpans.clear();
        }
        records.push_back(std::move(record));
        ids.push_back(row.id);
    };
    if (selected) for (auto id : *selected) add(sequence(id));
    else for (const auto& row : rows_) add(row);
    Document result;
    result.restore_session(std::move(records),ids,nextSequenceId_,groups_,nextGroupId_,std::move(settings));
    result.set_bulk_edit_memory_limit(bulkEditMemoryLimit_);
    return result;
}

Document Document::partition_document(PartitionId id) const {
    const auto range=partition_range(id);
    const auto at=std::find_if(partitions_.begin(),partitions_.end(),[id](const auto& part){return part.id==id;});
    return slice_columns(range,at->translation);
}

void Document::replace_layout(std::vector<Partition> parts, const std::vector<ColumnRange>& ranges) {
    validate_partitions(parts);
    Command command;
    command.cost=sizeof(Command);
    command.edits.emplace_back(PartitionPatch{std::move(parts)});
    std::size_t planned=0;
    for (const auto& row : rows_) {
        auto record=row_record(row);
        for (const auto range : ranges) append_range(record,row,range);
        account_bulk_memory(planned,row.symbols.size(),2);
        account_bulk_memory(planned,record.symbols.size(),2);
        command.cost+=sizeof(TextPatch)+row.symbols.size()+record.symbols.size();
        command.edits.emplace_back(TextPatch{row.id,0,row.symbols.text(),std::move(record.symbols),row.trace,{},row.protein,row.protein});
        command.edits.emplace_back(SpanPatch{row.id,std::move(record.traceSpans)});
        command.edits.emplace_back(MarksPatch{row.id,std::move(record.cellMarks)});
    }
    execute(std::move(command));
}

void Document::replace_partition_scheme(std::vector<Partition> parts) {
    validate_partitions(parts);
    std::vector<ColumnRange> ranges;
    const auto total=columns();
    std::size_t start=0,old=0,oldStart=0;
    for (auto& part:parts) {
        if (part.width>total-start) throw std::invalid_argument("Partition widths must cover the alignment exactly.");
        const ColumnRange range{start,part.width};
        ranges.push_back(range);
        if (partitions_.empty()) part.translation=slice_settings(translation_,range);
        else {
            const auto finish=start+part.width;
            while (oldStart+partitions_[old].width<=start) oldStart+=partitions_[old++].width;
            const auto& original=partitions_[old];
            part.translation=slice_settings(original.translation,{start-oldStart,
                std::min(finish,oldStart+original.width)-start});
            if (finish>oldStart+original.width) {
                std::string mask;
                auto column=start;
                while (column<finish) {
                    const auto& segment=partitions_[old];
                    const auto last=std::min(finish,oldStart+segment.width);
                    const auto width=last-column;
                    mask+=translation_mask(slice_settings(segment.translation,{column-oldStart,width}),width);
                    column=last;
                    if (column==oldStart+segment.width) oldStart+=partitions_[old++].width;
                }
                part.translation=annotate_from_mask(std::move(part.translation),mask,part.width);
            }
        }
        start+=part.width;
    }
    if (start!=total||parts.empty()) throw std::invalid_argument("Partition widths must cover the alignment exactly.");
    if(parts!=partitions_) replace_layout(std::move(parts),ranges);
}

void Document::split_partition(std::size_t column, std::string left, std::string right) {
    if (partitions_.empty()) {
        const auto width=columns();
        if (!column || column>=width) throw std::invalid_argument("Choose a column strictly inside the alignment.");
        const auto first=ColumnRange{0,column}, second=ColumnRange{column,width-column};
        replace_layout({{1,std::move(left),first.width,slice_settings(translation_,first)},
                        {2,std::move(right),second.width,slice_settings(translation_,second)}},{first,second});
        return;
    }
    const auto id=partition_at(column);
    if (!id) throw std::invalid_argument("Choose a column strictly inside a partition.");
    const auto range=partition_range(*id);
    if (range.start==column) throw std::invalid_argument("A partition boundary already exists here.");
    const auto offset=column-range.start;
    auto parts=partitions_;
    const auto next=next_partition(parts);
    auto at=std::find_if(parts.begin(),parts.end(),[&](const auto& part){return part.id==*id;});
    Partition second{next,std::move(right),range.width-offset,slice_settings(at->translation,{offset,range.width-offset})};
    *at=Partition{*id,std::move(left),offset,slice_settings(at->translation,{0,offset})};
    parts.insert(at+1,std::move(second));
    std::vector<ColumnRange> ranges;
    std::size_t start=0;
    for (const auto& part : parts) { ranges.push_back({start,part.width});start+=part.width; }
    replace_layout(std::move(parts),ranges);
}

const TranslationSettings& Document::partition_translation(PartitionId id) const {
    for (const auto& part : partitions_) if (part.id==id) return part.translation;
    throw std::out_of_range("Unknown partition.");
}

void Document::set_partition_translation(PartitionId id,TranslationSettings settings) {
    const auto bounds=partition_range(id);
    validate_translation_settings(settings);
    for (const auto& region : settings.regions)
        if (region.start+region.width>bounds.width) throw std::invalid_argument("Coding annotation exceeds the partition.");
    auto parts=partitions_;
    for (auto& part : parts) if (part.id==id) part.translation=std::move(settings);
    if (parts==partitions_) return;
    Command command;
    command.cost=sizeof(Command);
    command.edits.emplace_back(PartitionPatch{std::move(parts)});
    execute(std::move(command));
}

void Document::rename_partition(PartitionId id, std::string name) {
    (void)partition_range(id);
    auto parts=partitions_;
    for (auto& part : parts) if (part.id==id) part.name=std::move(name);
    if (parts==partitions_) return;
    validate_partitions(parts);
    Command command;
    command.cost=sizeof(Command);
    command.edits.emplace_back(PartitionPatch{std::move(parts)});
    execute(std::move(command));
}

void Document::merge_partitions(PartitionId left, PartitionId right, std::string name) {
    const auto first=partition_range(left),second=partition_range(right);
    if (first.start+first.width!=second.start) throw std::invalid_argument("Select two adjacent partitions in order.");
    auto parts=partitions_;
    auto at=std::find_if(parts.begin(),parts.end(),[left](const auto& part){return part.id==left;});
    auto following=std::next(at);
    if (at->translation.code!=following->translation.code ||
        (at->translation.custom!=following->translation.custom && (at->translation.custom || following->translation.custom)))
        throw std::invalid_argument("Use the same genetic code for both partitions before merging.");
    if (at->translation.frame!=following->translation.frame ||
        first.width%3 || !at->translation.regions.empty() || !following->translation.regions.empty()) {
        const auto mask=translation_mask(at->translation,first.width)+
                        translation_mask(following->translation,second.width);
        at->translation=annotate_from_mask(at->translation,mask,mask.size());
    }
    at->width+=second.width;
    at->name=std::move(name);
    parts.erase(following);
    validate_partitions(parts);
    Command command;
    command.cost=sizeof(Command);
    command.edits.emplace_back(PartitionPatch{std::move(parts)});
    execute(std::move(command));
}

void Document::reorder_partitions(const std::vector<PartitionId>& ordered) {
    if (ordered.size()!=partitions_.size()) throw std::invalid_argument("Reorder every partition.");
    std::vector<Partition> parts;
    std::vector<ColumnRange> ranges;
    for (const auto id : ordered) {
        ranges.push_back(partition_range(id));
        parts.push_back(*std::find_if(partitions_.begin(),partitions_.end(),[id](const auto& part){return part.id==id;}));
    }
    if (parts==partitions_) return;
    replace_layout(std::move(parts),ranges);
}

void Document::delete_partitions(const std::vector<PartitionId>& removed) {
    for (const auto id : removed) (void)partition_range(id);
    std::vector<Partition> parts;
    std::vector<ColumnRange> ranges;
    for (const auto& part : partitions_) if (std::find(removed.begin(),removed.end(),part.id)==removed.end()) {
        parts.push_back(part);
        ranges.push_back(partition_range(part.id));
    }
    if (parts.empty()) throw std::invalid_argument("Keep at least one partition. Clear partitioning to keep all columns.");
    if (parts==partitions_) return;
    replace_layout(std::move(parts),ranges);
}

void Document::clear_partitions() {
    if (partitions_.empty()) return;
    auto settings=partitions_.front().translation;
    const bool annotated=std::any_of(partitions_.begin(),partitions_.end(),[](const auto& part){
        return !part.translation.regions.empty() || part.translation.frame!=1;
    });
    if (annotated) {
        std::string mask;
        for (const auto& part:partitions_) mask+=translation_mask(part.translation,part.width);
        settings=annotate_from_mask(std::move(settings),mask,mask.size());
    }
    Command command;
    command.cost=sizeof(Command);
    command.edits.emplace_back(PartitionPatch{});
    if (settings!=translation_) command.edits.emplace_back(TranslationPatch{std::move(settings)});
    execute(std::move(command));
}


void Document::adopt_partition_layout(const Document& source,const std::vector<SequenceId>& excluded) {
    const std::unordered_set<SequenceId> removed(excluded.begin(),excluded.end());
    for (const auto id:removed) (void)sequence(id);
    if (!removed.empty() && source.rows_.size()!=rows_.size())
        throw std::invalid_argument("Cannot add and exclude samples in the same partition operation.");
    if (source.rows_.size()<rows_.size()) throw std::invalid_argument("Partition operations must retain all samples.");
    validate_partitions(source.partitions_);
    Command command;
    command.cost=sizeof(Command);
    if (partitions_!=source.partitions_) command.edits.emplace_back(PartitionPatch{source.partitions_});
    if (translation_!=source.translation_) command.edits.emplace_back(TranslationPatch{source.translation_});
    std::size_t planned=0;
    for (const auto& row : rows_) {
        if (removed.contains(row.id)) continue;
        const auto& delta=source.sequence(row.id);
        if (row.kind!=delta.kind) throw std::invalid_argument("Partition operations must retain row types.");
        const auto& before=row.symbols.text();
        const auto& after=delta.symbols.text();
        if (before!=after || row.trace!=delta.trace) {
            account_bulk_memory(planned,before.size(),2);
            account_bulk_memory(planned,after.size(),2);
            command.cost+=sizeof(TextPatch)+before.size()+after.size();
            command.edits.emplace_back(TextPatch{row.id,0,before,after,row.trace,delta.trace,row.protein,row.protein});
        }
        if (row.traceSpans!=delta.traceSpans) command.edits.emplace_back(SpanPatch{row.id,delta.traceSpans});
        if (row.cellMarks!=delta.cellMarks || before.size()!=after.size()) command.edits.emplace_back(MarksPatch{row.id,delta.cellMarks});
    }
    if (source.rows_.size()>rows_.size()) {
        const auto first=std::find_if(source.rows_.begin(),source.rows_.end(),[&](const auto& row){return !find_sequence(row.id);});
        const auto index=static_cast<std::size_t>(first-source.rows_.begin());
        const auto count=source.rows_.size()-rows_.size();
        if (first==source.rows_.end() || count>source.rows_.size()-index)
            throw std::invalid_argument("Invalid additional rows.");
        std::vector<Sequence> added(first,first+static_cast<std::ptrdiff_t>(count));
        for (const auto& row : added) {
            if (row.id<nextSequenceId_ || find_sequence(row.id)) throw std::invalid_argument("Invalid added sequence ID.");
            account_bulk_memory(planned,row.symbols.size(),2);
            command.cost+=sizeof(Sequence)+row.name.size()+row.symbols.size()+protein_storage_bytes(row.protein);
        }
        command.edits.emplace_back(RowSplice{index,0,count,{},std::move(added)});
    }
    for (auto end=rows_.size();end>0;) {
        if (!removed.contains(rows_[end-1].id)) { --end;continue; }
        const auto last=end;
        while (end && removed.contains(rows_[end-1].id)) {
            const auto& row=rows_[--end];
            command.cost+=sizeof(Sequence)+row.name.size()+row.symbols.size()+
                trace_storage_bytes(row.trace)+protein_storage_bytes(row.protein)+row.cellMarks.size()*sizeof(CellRange);
            for (const auto& span:row.traceSpans) command.cost+=sizeof(TraceSpan)+trace_storage_bytes(span.link);
        }
        command.cost+=sizeof(RowSplice);
        command.edits.emplace_back(RowSplice{end,last-end,0,{},{}});
    }
    if (!command.edits.empty()) execute(std::move(command));
    nextSequenceId_=std::max(nextSequenceId_,source.nextSequenceId_);
}

void Document::apply_partition(PartitionId id, const Document& source, bool keepWidth) {
    const auto range=partition_range(id);
    for (const auto& row : source.rows()) (void)sequence(row.id);
    std::size_t width=std::max(source.columns(),keepWidth?range.width:std::size_t{0});
    if (width<range.width) for (const auto& row : rows_) if (!source.find_sequence(row.id)) {
        const auto text=std::string_view(row.symbols.text()).substr(range.start,range.width);
        const auto last=text.find_last_not_of("~");
        if (last!=std::string_view::npos) width=std::max(width,last+1);
    }
    if (!width) throw std::invalid_argument("This would remove the entire partition. Use Manage partitions to delete it.");
    auto parts=partitions_;
    for (auto& part : parts) if (part.id==id) {
        part.width=width;part.translation=source.translation_settings();
    }
    validate_partitions(parts);
    Command command;
    command.cost=sizeof(Command);
    if (!source.undo_.empty()) {
        const auto location=[&](bool forward) {
            auto result=residue_location(source.undo_.back(),forward);
            if (result) result->start+=range.start;
            return result;
        };
        command.undoLocation=location(false);
        command.redoLocation=location(true);
    }
    if (parts!=partitions_) command.edits.emplace_back(PartitionPatch{std::move(parts)});
    std::size_t planned=0;
    const auto update=[&](const Sequence& row,const Sequence* local) {
        if (local && local->kind!=row.kind) throw std::invalid_argument("Partition edit changed a sample's sequence type.");
        Record record=row_record(row);
        append_range(record,row,{0,range.start});
        if (local) append_range(record,*local,{0,width});
        else {
            append_range(record,row,{range.start,std::min(width,range.width)});
            record.symbols.resize(range.start+width,'~');
        }
        const auto end=range.start+range.width;
        append_range(record,row,{end,row.symbols.size()-end});
        const auto before=row.symbols.text().substr(range.start,range.width);
        auto after=record.symbols.substr(range.start,width);
        if (before!=after) {
            account_bulk_memory(planned,before.size(),2);
            account_bulk_memory(planned,after.size(),2);
            command.cost+=sizeof(TextPatch)+before.size()+after.size();
            command.edits.emplace_back(TextPatch{row.id,range.start,before,std::move(after),row.trace,{},row.protein,row.protein});
        }
        if (row.traceSpans!=record.traceSpans)
            command.edits.emplace_back(SpanPatch{row.id,std::move(record.traceSpans)});
        if (row.cellMarks!=record.cellMarks || before.size()!=width)
            command.edits.emplace_back(MarksPatch{row.id,std::move(record.cellMarks)});
    };
    if (width==range.width) for (const auto& row : source.rows()) update(sequence(row.id),&row);
    else for (const auto& row : rows_) update(row,source.find_sequence(row.id));
    if (!command.edits.empty()) execute(std::move(command));
}

void Document::edit_partition(PartitionId id, const std::function<void(Document&)>& edit, bool keepWidth) {
    auto local=partition_document(id);
    edit(local);
    apply_partition(id,local,keepWidth);
}

void Document::add_partition_records(PartitionId id,std::vector<Record> records,std::size_t position,bool fillMissing) {
    if (records.empty()) return;
    const auto original=partition_range(id);
    auto width=original.width;
    for (const auto& record : records) width=std::max(width,record.symbols.size());
    if (width>std::string{}.max_size()-columns()+original.width)
        throw std::length_error("Added sequence would exceed the alignment width limit.");
    std::vector<SequenceId> rows;
    for (const auto& row : rows_) rows.push_back(row.id);
    auto draft=subset(rows);
    if (width>original.width) {
        if (rows.empty()) {
            auto parts=draft.partitions_;
            for (auto& part : parts) if (part.id==id) part.width=width;
            draft.restore_partitions(std::move(parts));
        } else {
            auto local=draft.partition_document(id);
            local.replace(local.rows().front().id,original.width,0,std::string(width-original.width,'~'));
            draft.apply_partition(id,local,true);
        }
    }
    const auto range=draft.partition_range(id);
    auto local=draft.partition_document(id);
    std::unordered_set<SequenceId> filled;
    std::vector<Replacement> replacements;
    std::vector<Record> additions;
    for (auto& record : records) {
        SequenceId match=0;
        if (fillMissing) for (const auto& row : local.rows()) if (row.name==record.name) {
            if (match) throw std::invalid_argument("Multiple samples share the name "+record.name+".");
            match=row.id;
        }
        if (match) {
            const auto& row=local.sequence(match);
            const auto kind=record.kind==RowKind::Automatic?inferred_row_kind(record.symbols):record.kind;
            if (kind!=row.kind || row.trace || !row.traceSpans.empty() ||
                !std::all_of(row.symbols.text().begin(),row.symbols.text().end(),is_gap) ||
                !filled.insert(match).second || !record.traceSpans.empty())
                throw std::invalid_argument("Cannot fill the segment for "+row.name+" without replacing existing data or changing its type.");
            record.symbols.resize(range.width,'~');
            replacements.push_back({match,0,row.symbols.size(),std::move(record.symbols),record.trace});
        } else {
            const auto length=record.symbols.size();
            for (auto& span : record.traceSpans) span.start+=range.start;
            if (record.trace) record.traceSpans.push_back({range.start,length,std::exchange(record.trace,{})});
            for (auto& mark : record.cellMarks) { mark.start+=range.start;mark.end+=range.start; }
            record.symbols.insert(0,range.start,'~');
            record.symbols.resize(draft.columns(),'~');
            additions.push_back(std::move(record));
        }
    }
    if (!replacements.empty()) {
        local.replace_many(replacements);
        draft.apply_partition(id,local,true);
    }
    draft.insert_records(std::move(additions),position);
    adopt_partition_layout(draft);
}

void Document::replace_in_partition(PartitionId id,const Replacement& replacement) {
    const auto range=partition_range(id);
    auto edit=replacement;
    if (edit.start<range.start || edit.start-range.start>range.width || edit.count>range.width-(edit.start-range.start))
        throw std::out_of_range("Edit outside partition.");
    edit.start-=range.start;
    const std::vector<SequenceId> selected{edit.id};
    auto local=slice_columns(range,partition_translation(id),&selected);
    local.replace_many({edit});
    apply_partition(id,local,true);
}

std::optional<TraceSpan> Document::trace_span(SequenceId id, std::size_t column) const {
    const auto& row=sequence(id);
    if (row.trace && column<=row.symbols.size()) return TraceSpan{0,row.symbols.size(),row.trace};
    for (const auto& span : row.traceSpans)
        if (column>=span.start && (column-span.start<span.width ||
            (column==columns() && column-span.start==span.width))) return span;
    if (const auto part=partition_at(column);part && is_gap(row.symbols.text()[column])) {
        const auto range=partition_range(*part);
        const TraceSpan* nearest=nullptr;
        std::size_t distance=std::numeric_limits<std::size_t>::max();
        for (const auto& span : row.traceSpans) {
            if (span.start<range.start || span.start>=range.start+range.width) continue;
            const auto delta=span.start>column?span.start-column:column-(span.start+span.width-1);
            if (delta<distance) { distance=delta;nearest=&span; }
        }
        if (nearest) return *nearest;
    }
    return {};
}

Sequence Document::trace_sequence(SequenceId id, const TraceSpan& span) const {
    const auto& row=sequence(id);
    return {id,row.name,SequenceBuffer(row.symbols.text().substr(span.start,span.width),row.kind),
            row.kind,span.link,row.representation,row.groupId,row.protein};
}

std::vector<TraceSpan> Document::edited_trace_spans(const Sequence& row,const Replacement& edit,
                                                   std::string_view after) const {
    std::vector<TraceSpan> spans;
    const auto end=edit.start+edit.count;
    bool assigned=false;
    for (auto span : row.traceSpans) {
        const auto last=span.start+span.width;
        const bool explicitLink=edit.trace && *edit.trace && (*edit.trace)->original==span.link->original && !assigned;
        if (last<=edit.start && !(explicitLink && !edit.count && last==edit.start)) {
            spans.push_back(std::move(span));continue;
        }
        if (span.start>=end && !(span.start==edit.start && !edit.count && (!edit.trace || explicitLink))) {
            span.start=span.start-edit.count+after.size();
            spans.push_back(std::move(span));continue;
        }
        if (edit.trace && !*edit.trace && edit.start<=span.start && end>=last) continue;
        if (edit.transfers && edit.transfers->size()==1 && edit.transfers->front().reverse &&
            edit.start<=span.start && end>=last && after.size()==edit.count) {
            span.start=edit.start+(end-last);
            span.link=reversed_trace(span.link);
            spans.push_back(std::move(span));continue;
        }
        auto local=trace_sequence(row.id,span);
        const auto spanStart=span.start;
        const auto first=std::max(edit.start,span.start);
        const auto removed=std::min(end,last)-first;
        const bool contained=edit.start>=span.start && end<=last;
        if (!contained && after.size()!=edit.count && !after.empty())
            throw std::invalid_argument("This edit spans independent chromatogram regions. Edit their segments separately.");
        const auto newText=contained?after:after.empty()?std::string_view{}:after.substr(first-edit.start,removed);
        span.link=contained && edit.trace ? *edit.trace :
            edited_trace(local,first-span.start,removed,std::string(newText));
        assigned=assigned || (contained && edit.trace.has_value());
        span.width=span.width-removed+newText.size();
        if (span.start>edit.start && after.empty()) span.start=edit.start;
        if (span.width && span.link) {
            auto text=local.symbols.text();
            text.replace(first-spanStart,removed,newText);
            local.symbols=SequenceBuffer(std::move(text));local.trace=span.link;validate_trace(local);
            spans.push_back(std::move(span));
        }
    }
    if (edit.trace && *edit.trace && !assigned)
        throw std::invalid_argument("Choose one chromatogram region for the edit.");
    std::sort(spans.begin(),spans.end(),[](const auto& a,const auto& b){return a.start<b.start;});
    return spans;
}

void Document::change_trace_span(SequenceId id,std::size_t start,std::shared_ptr<const TraceLink> link) {
    const auto& row=sequence(id);
    if (row.trace) { replace_many({{id,0,0,{},link}});return; }
    auto spans=row.traceSpans;
    auto found=std::find_if(spans.begin(),spans.end(),[start](const auto& span){return span.start==start;});
    if (found==spans.end()) throw std::out_of_range("No trace at the selected location.");
    const auto bytes=trace_storage_bytes(found->link)+trace_storage_bytes(link);
    if (link) {
        auto check=trace_sequence(id,*found);check.trace=link;validate_trace(check);
        found->link=std::move(link);
    } else spans.erase(found);
    Command command;
    command.cost=sizeof(Command)+bytes;
    command.edits.emplace_back(SpanPatch{id,std::move(spans)});
    execute(std::move(command));
}

void Document::clear_partition_segments(PartitionId id,const std::vector<SequenceId>& rows) {
    edit_partition(id,[&](Document& local) {
        std::vector<Replacement> changes;
        for (const auto row : rows) {
            const auto old=local.sequence(row).symbols.size();
            changes.push_back({row,0,old,std::string(old,'~'),std::shared_ptr<const TraceLink>{}});
        }
        local.replace_many(changes);
    },true);
}

}
