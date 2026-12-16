#include "gui/main_window.hpp"
#include "gui/alignment_view.hpp"
#include "gui/mafft_dialog.hpp"
#include "gui/partitions_dialog.hpp"
#include <QInputDialog>
#include <QMessageBox>
#include <QStatusBar>
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <unordered_map>

namespace kleiotide {
std::optional<PartitionId> MainWindow::active_partition() const {
    if (const auto& selected=view_->fragment()) {
        const auto first=document_->partition_at(selected->start);
        if (first && document_->partition_at(selected->start+selected->width-1)==first) return first;
        return {};
    }
    if (const auto caret=view_->caret()) {
        auto column=caret->second;
        if (column && column==document_->columns()) --column;
        return document_->partition_at(column);
    }
    return {};
}

std::optional<PartitionId> MainWindow::choose_destination_partition(const QString& title) {
    if (document_->partitions().empty()) return {};
    const auto parts=choose_partition_scope(this,*document_,title,false,active_partition());
    if (!parts) return {};
    return parts->front();
}

bool MainWindow::add_rows_to_partition(PartitionId id,std::vector<Record> records,std::size_t position) {
    const auto range=document_->partition_range(id);
    const bool canFill=std::any_of(records.begin(),records.end(),[&](const Record& record) {
        return std::any_of(document_->rows().begin(),document_->rows().end(),[&](const Sequence& sample) {
            const auto segment=std::string_view(sample.symbols.text()).substr(range.start,range.width);
            return record.name==sample.name && std::all_of(segment.begin(),segment.end(),is_gap);
        });
    });
    bool fill=false;
    if (canFill) {
        bool ok=false;
        const auto choice=QInputDialog::getItem(this,"Matching sample names",
            "How should the incoming sequences be added?",
            {"Fill matching empty segments and add unmatched samples","Add all as new samples"},0,false,&ok);
        if (!ok) return false;
        fill=choice.startsWith("Fill");
    }
    document_->add_partition_records(id,std::move(records),position,fill);
    return true;
}

bool MainWindow::choose_edit_scope(const QString& title,bool alwaysAsk) {
    if (document_->partitions().empty()) return true;
    auto id=alwaysAsk?std::nullopt:active_partition();
    if (!id) id=choose_destination_partition(title);
    if (!id) return false;
    document_->set_edit_partition_scope(id);
    return true;
}

void MainWindow::open_partition_result(std::shared_ptr<Document> result,const QString& title,const QString& report) {
    auto* window=new MainWindow;
    window->setAttribute(Qt::WA_DeleteOnClose);
    window->install_document(std::move(result),{},false);
    window->inputOrigin_=output_source_path();
    window->resultLabel_=title;
    window->mafftReport_=report;
    window->update_state();
    window->show();
}
std::shared_ptr<Document> MainWindow::analysis_scope(const QString& title,
                                                      std::optional<Document::ColumnRange>& selected) {
    if (document_->partitions().empty()) return document_;
    const auto ids=choose_partition_scope(this,*document_,title);
    if (!ids) return {};
    try {
    std::vector<Document::ColumnRange> ranges;
    std::size_t output=0,begin=0,end=0;
    bool intersects=false;
    for (auto id : *ids) {
        const auto range=document_->partition_range(id);
        ranges.push_back(range);
        if (selected) {
            const auto first=std::max(range.start,selected->start);
            const auto last=std::min(range.start+range.width,selected->start+selected->width);
            if (first<last) {
                if (!intersects) begin=output+first-range.start;
                end=output+last-range.start;
                intersects=true;
            }
        }
        output+=range.width;
    }
    if (selected) {
        if (intersects) selected=Document::ColumnRange{begin,end-begin};
        else selected.reset();
    }
    std::vector<Record> records;
    std::vector<SequenceId> rows;
    for (const auto& row : document_->rows()) {
        Record record{row.name,{},row.kind,{},row.representation,row.groupId,row.protein};
        record.symbols.reserve(output);
        for (const auto range : ranges) record.symbols.append(row.symbols.text(),range.start,range.width);
        rows.push_back(row.id);records.push_back(std::move(record));
    }
    auto result=std::make_shared<Document>();
    result->restore_session(std::move(records),rows,document_->next_sequence_id(),
                            document_->groups(),document_->next_group_id());
    return result;
    } catch (const std::exception& error) {
        QMessageBox::warning(this,title,QString::fromUtf8(error.what()));
        return {};
    }
}

bool MainWindow::apply_trace_operation(const QString& title,
                                       const std::function<bool(std::shared_ptr<Document>,const QString&)>& operation,
                                       const std::optional<std::vector<PartitionId>>& preselected) {
    auto chosen=preselected;
    if (!chosen && !document_->partitions().empty()) {
        chosen=choose_partition_scope(this,*document_,title);
        if (!chosen) return false;
    }
    set_busy(true,title);
    try {
        if (!chosen || chosen->empty()) {
            const bool changed=operation(document_,{});
            set_busy(false);return changed;
        }
        std::vector<SequenceId> rows;
        for (const auto& row : document_->rows()) rows.push_back(row.id);
        auto result=document_->subset(rows);
        bool changed=false;
        for (const auto id : *chosen) {
            const auto& parts=result.partitions();
            const auto part=std::find_if(parts.begin(),parts.end(),[id](const auto& p){return p.id==id;});
            auto local=std::make_shared<Document>(result.partition_document(id));
            const auto name=QString::fromStdString(part->name);
            statusBar()->showMessage(name);
            if (operation(local,name)) {
                result.apply_partition(id,*local,true);
                changed=true;
            }
        }
        if (changed) document_->adopt_partition_layout(result);
        set_busy(false);return changed;
    } catch (const std::exception& error) {
        set_busy(false);
        QMessageBox::warning(this,title,QString::fromUtf8(error.what()));
        return false;
    }
}

bool MainWindow::apply_trace_processing(const QString& title,const std::vector<SequenceId>& selected,
        const std::function<bool(std::shared_ptr<Document>,const std::vector<SequenceId>&,const QString&)>& operation) {
    return apply_trace_operation(title,[&](std::shared_ptr<Document> source,const QString& partition) {
        if (std::none_of(source->rows().begin(),source->rows().end(),
                         [](const auto& row){return !row.traceSpans.empty();}))
            return operation(source,selected,partition);
        std::vector<Record> records;
        std::vector<SequenceId> ids,scope;
        std::unordered_map<SequenceId,std::vector<SequenceId>> virtualIds;
        auto next=source->next_sequence_id();
        const auto included=[&](SequenceId id){ return std::find(selected.begin(),selected.end(),id)!=selected.end(); };
        for (const auto& row : source->rows()) {
            if (row.traceSpans.empty()) {
                records.push_back({row.name,row.symbols.text(),row.kind,row.trace,row.representation,row.groupId,row.protein});
                ids.push_back(row.id);
                if (included(row.id)) scope.push_back(row.id);
                continue;
            }
            auto& local=virtualIds[row.id];
            for (const auto& span : row.traceSpans) {
                if (next==std::numeric_limits<SequenceId>::max()) throw std::overflow_error("Trace scope IDs exhausted.");
                const auto name=row.name+" ["+std::to_string(span.start+1)+"–"+std::to_string(span.start+span.width)+"]";
                records.push_back({name,row.symbols.text().substr(span.start,span.width),row.kind,span.link});
                local.push_back(next);ids.push_back(next);
                if (included(row.id)) scope.push_back(next);
                ++next;
            }
        }
        auto working=std::make_shared<Document>();
        working->restore_session(std::move(records),ids,next,source->groups(),source->next_group_id());
        if (!operation(working,scope,partition)) return false;
        records.clear();ids.clear();
        for (const auto& row : source->rows()) {
            Record record{row.name,row.symbols.text(),row.kind,row.trace,row.representation,
                          row.groupId,row.protein,row.traceSpans,row.cellMarks};
            if (const auto found=virtualIds.find(row.id);found!=virtualIds.end()) {
                for (std::size_t i=0;i<row.traceSpans.size();++i) {
                    auto& span=record.traceSpans[i];
                    const auto& result=working->sequence(found->second[i]);
                    if (result.symbols.size()!=span.width || !result.trace)
                        throw std::invalid_argument("Trace processing changed the boundaries or removed a link.");
                    span.link=result.trace;
                    record.symbols.replace(span.start,span.width,result.symbols.text());
                }
            } else {
                const auto& result=working->sequence(row.id);
                record.symbols=result.symbols.text();record.trace=result.trace;
            }
            ids.push_back(row.id);records.push_back(std::move(record));
        }
        Document result;
        result.restore_session(std::move(records),ids,source->next_sequence_id(),source->groups(),
                               source->next_group_id(),source->translation_settings());
        source->adopt_partition_layout(result);
        return true;
    });
}

std::shared_ptr<Document> MainWindow::trace_export_scope(const QString& title,bool multiple) {
    const auto& parts=document_->partitions();
    const bool withSpans=std::any_of(document_->rows().begin(),document_->rows().end(),
                                     [](const auto& row){return !row.traceSpans.empty();});
    if (parts.empty() && !withSpans) return document_;
    const auto selected=choose_partition_scope(this,*document_,title,multiple,active_partition());
    if (!selected) return {};
    std::vector<Record> records;
    const auto names=view_->selected_ids();
    for (const auto& row : document_->rows()) {
        if (!names.empty() && std::find(names.begin(),names.end(),row.id)==names.end()) continue;
        if (row.trace) records.push_back({row.name,row.symbols.text(),row.kind,row.trace});
        for (const auto& span : row.traceSpans) {
            const auto id=document_->partition_at(span.start);
            if (id && std::find(selected->begin(),selected->end(),*id)==selected->end()) continue;
            const auto at=std::find_if(parts.begin(),parts.end(),[id](const auto& part){return part.id==id;});
            const auto name=at!=parts.end()?at->name:std::to_string(span.start+1);
            records.push_back({row.name+"_"+name,row.symbols.text().substr(span.start,span.width),row.kind,span.link});
        }
    }
    if (records.empty()) {
        QMessageBox::information(this,title,"No linked traces in the chosen scope.");
        return {};
    }
    auto result=std::make_shared<Document>();
    result->load(std::move(records));
    return result;
}

void MainWindow::start_partition_mafft(MafftConfiguration configuration,
        std::optional<Document::ColumnRange> range,std::vector<PartitionId> chosen) {
    struct Batch {
        std::shared_ptr<Document> result;
        std::vector<PartitionId> chosen;
        std::size_t next=0,completed=0;
        QString report;
        std::function<void()> advance;
    };
    try {
        auto ids=configuration.selectedRows;
        const bool selectedOnly=!ids.empty();
        if (!selectedOnly) for (const auto& row:document_->rows()) ids.push_back(row.id);
        auto batch=std::make_shared<Batch>();
        batch->result=std::make_shared<Document>(document_->subset(ids));
        if (selectedOnly) {
            std::vector<PartitionId> discard;
            for (const auto& part:batch->result->partitions())
                if (std::find(chosen.begin(),chosen.end(),part.id)==chosen.end()) discard.push_back(part.id);
            if (!discard.empty()) batch->result->delete_partitions(discard);
        }
        batch->chosen=std::move(chosen);
        auto* progress=new MafftProgress(this);
        set_busy(true,"Preparing partition alignments…");
        const auto finish=[this,progress](const std::shared_ptr<Batch>& state,const QString& error,bool cancelled) {
            progress->cancel_requested={};
            mafftReport_=state->report;
            set_busy(false);
            progress->completed(error);
            if (error.isEmpty() && !cancelled && state->completed) open_partition_result(state->result,"MAFFT — partitioned alignment",state->report);
            if (cancelled) statusBar()->showMessage("Partition alignment cancelled.",5000);
        };
        const std::weak_ptr<Batch> weak=batch;
        batch->advance=[this,weak,configuration,range,progress,finish] {
            auto state=weak.lock();
            if (!state) return;
            try {
                while (state->next<state->chosen.size()) {
                    const auto id=state->chosen[state->next++];
                    const auto original=document_->partition_range(id);
                    const auto& parts=document_->partitions();
                    const auto name=QString::fromStdString(std::find_if(parts.begin(),parts.end(),
                        [id](const auto& part){return part.id==id;})->name);
                    std::optional<Document::ColumnRange> localRange;
                    if (range) {
                        const auto first=std::max(range->start,original.start);
                        const auto last=std::min(range->start+range->width,original.start+original.width);
                        if (first>=last) { state->report+=name+" · outside selected columns\n";continue; }
                        localRange=Document::ColumnRange{first-original.start,last-first};
                    }
                    auto local=std::make_shared<Document>(state->result->partition_document(id));
                    auto options=configuration;
                    const auto has_data=[&](SequenceId sequence) {
                        const auto& row=local->sequence(sequence);
                        if (row.kind!=options.options.molecule) return false;
                        const auto text=std::string_view(row.symbols.text()).substr(localRange?localRange->start:0,
                                                                                  localRange?localRange->width:row.symbols.size());
                        return std::any_of(text.begin(),text.end(),[](char c){return !is_gap(c);});
                    };
                    if (options.templateRequest) {
                        auto& request=*options.templateRequest;
                        std::erase_if(request.targets,[&](auto row){return !has_data(row);});
                        std::erase_if(request.templates,[&](auto row){return !has_data(row);});
                        if (request.targets.empty() || request.templates.empty()) {
                            state->report+=name+" · no eligible target or template\n";continue;
                        }
                    } else {
                        auto selected=options.selectedRows;
                        if (selected.empty()) for (const auto& row:local->rows()) selected.push_back(row.id);
                        std::erase_if(selected,[&](auto row){return !has_data(row);});
                        if (selected.size()<2) { state->report+=name+" · fewer than two eligible rows\n";continue; }
                        if (localRange) local=std::make_shared<Document>(local->subset(selected));
                        else options.selectedRows=std::move(selected);
                    }
                    auto* run=new MafftRun(local,std::move(options),localRange,this);
                    progress->set_status(name+" · preparing MAFFT");
                    progress->cancel_requested=[run]{run->cancel();};
                    run->status=[progress,name](const QString& status){progress->set_status(name+" · "+status);};
                    run->log=[progress](const QString& log){progress->append_log(log);};
                    run->finished=[state,run,progress,finish,id,name](std::shared_ptr<Document> output,const QString& report,
                                                                    const QString& error,bool cancelled) {
                        run->deleteLater();
                        progress->cancel_requested={};
                        state->report+=name+"\n"+report+"\n";
                        if (cancelled || !error.isEmpty() || !output) { finish(state,error,cancelled);return; }
                        try { state->result->apply_partition(id,*output);++state->completed; }
                        catch (const std::exception& failure) { finish(state,QString::fromUtf8(failure.what()),false);return; }
                        state->advance();
                    };
                    run->start();
                    return;
                }
                finish(state,state->completed?QString{}:QString("No chosen partition had sufficient data."),false);
            } catch (const std::exception& error) { finish(state,QString::fromUtf8(error.what()),false); }
        };
        progress->show();
        batch->advance();
    } catch (const std::exception& error) {
        set_busy(false);QMessageBox::warning(this,"MAFFT partitions",QString::fromUtf8(error.what()));
    }
}
}
