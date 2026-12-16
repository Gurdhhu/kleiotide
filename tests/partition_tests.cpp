#include "core/concatenation.hpp"
#include "core/fasta.hpp"
#include "core/merge.hpp"
#include "core/row_selection.hpp"
#include "core/session.hpp"
#include "core/translation.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <sstream>
#include <stdexcept>

using namespace kleiotide;

namespace {
void require(bool condition,const char* explanation) {
    if (!condition) throw std::runtime_error(explanation);
}
void reject(const auto& action) {
    try { action(); }
    catch (const std::invalid_argument&) { return; }
    throw std::runtime_error("Expected an invalid partition operation to be rejected.");
}
std::shared_ptr<const TraceLink> trace(std::string calls) {
    auto original=std::make_shared<Chromatogram>();
    original->calls=std::move(calls);
    original->quality.assign(original->calls.size(),35);
    for (auto& channel : original->channels) channel.assign(128,0);
    auto link=std::make_shared<TraceLink>();
    link->original=original;
    for (std::size_t i=0;i<original->calls.size();++i) {
        original->peaks.push_back(12+8*i);
        link->originalCalls.push_back(i);
    }
    return link;
}
Document roundtrip(const Document& document) {
    std::ostringstream output;
    write_session(output,document);
    std::istringstream input(output.str());
    const auto session=read_session(input);
    require(session.formatVersion==8,"Partition and trace span format was not written.");
    return session.document;
}
}

int main() try {
    Document its,lsu;
    const auto itsTrace=trace("ACT"),lsuTrace=trace("GCT");
    its.load({{"ITS_A suffix","AC~T",RowKind::Nucleotide,itsTrace},
              {"ITS_B suffix","AC"}, {"ignored","#####",RowKind::Mask}});
    lsu.load({{"LSU_A suffix","GCT",RowKind::Nucleotide,lsuTrace},
              {"LSU_C suffix","G-T"}});
    const std::vector<ConcatenationInput> inputs{{"ITS",&its},{"LSU",&lsu}};
    const auto identifier=[](std::size_t,std::string_view name) {
        return std::string(name.substr(name.find('_')+1,1));
    };
    const auto exact=preview_concatenation(inputs,RowKind::Nucleotide);
    require(exact.samples.size()==4,"Exact matching improperly removed header fields.");
    const auto preview=preview_concatenation(inputs,RowKind::Nucleotide,{},identifier);
    require(preview.width==7 && preview.samples.size()==3 && preview.occupancy==std::vector<std::size_t>{0,2,1},
            "Identifier matching returned the wrong sample occupancy or widths.");
    require(preview.excluded==std::vector<std::size_t>{1,0},"Mask was not excluded.");
    require(std::abs(preview.missingPercent-100.0*11/21)<0.00001 &&
            preview.hasSharedData==std::vector<bool>{true,true},"Padded, absent or gapped sites were counted as known.");
    const auto filtered=preview_concatenation(inputs,RowKind::Nucleotide,{},identifier,2);
    require(filtered.samples.size()==1 && filtered.samples.front().name=="A" && filtered.filteredSamples==2 &&
            filtered.occupancy==std::vector<std::size_t>{0,0,1} &&
            std::abs(filtered.missingPercent-100.0/7)<0.00001,"Minimum partition coverage and missingness must use retained samples.");
    Document disconnected;
    disconnected.load({{"ITS_A suffix","NN?"},{"ITS_B suffix","~~~"},{"unshared","TAG"}});
    const auto isolated=preview_concatenation({{"ITS",&its},{"Ragged",&disconnected}},RowKind::Nucleotide);
    require(isolated.hasSharedData==std::vector<bool>{false,false},"Unknown-only and gap-only rows cannot connect partitions.");
    require(isolated.connectedGroups==2 && isolated.samplesWithData==std::vector<std::size_t>{2,1},
            "Shared-sample diagnostics should identify disconnected groups.");
    const auto retainedSingle=preview_concatenation(inputs,RowKind::Nucleotide,
        std::vector<std::vector<std::string>>{{"empty","",""},{"single","ITS_A suffix",""}},{},1);
    require(retainedSingle.samples.size()==1 && retainedSingle.samples.front().knownSites==std::vector<std::size_t>{3,0},
            "Minimum of one must retain single-locus samples and filter completely empty samples.");

    const auto allFiltered=preview_concatenation({{"ITS",&its},{"Ragged",&disconnected}},RowKind::Nucleotide,{},{},2);
    require(allFiltered.samples.empty() && allFiltered.filteredSamples==3,"Empty results must report all excluded samples.");

    const std::vector<std::vector<std::string>> mapping{{"new_A","ITS_A suffix","LSU_A suffix"},{"new_C","","LSU_C suffix"}};
    const auto mapped=preview_concatenation(inputs,RowKind::Nucleotide,mapping);
    require(mapped.samples[1].sources[0]==0 && mapped.unmapped[0]==1,"Blank and unmapped table cells were not distinguished.");
    reject([&]{preview_concatenation(inputs,RowKind::Nucleotide,{},[](auto,auto){return "duplicate";});});
    reject([&]{preview_concatenation(inputs,RowKind::Nucleotide,{},[](auto,auto){return "";});});
    reject([&]{preview_concatenation(inputs,RowKind::Nucleotide,
        std::vector<std::vector<std::string>>{{"wrong","ITS_X",""}});});

    auto result=concatenate_alignments(inputs,preview);
    {
        auto shifted=result.subset({1,2,3});
        shifted.mark_cells(1,{{3,4},{4,5}});
        require(shifted.slide({1},3,1,3)==3 && shifted.partition_range(2).start==7,
                "Dragging adjacent to a partition boundary must grow it by the full offset.");
        require(shifted.sequence(1).symbols.text()=="AC~~~~TGCT" &&
                shifted.sequence(2).symbols.text()=="AC~~~~~~~~" &&
                shifted.sequence(3).symbols.text()=="~~~~~~~G-T",
                "The next partition should shift unchanged and unselected rows should be gap-padded.");
        const auto marked=[&](auto column) {
            const auto& ranges=shifted.sequence(1).cellMarks;
            return std::any_of(ranges.begin(),ranges.end(),[&](const auto& range){return column>=range.start && column<range.end;});
        };
        require(shifted.sequence(1).traceSpans.back().start==7 && !marked(3) && marked(6) && marked(7) && !marked(8),
                "Slide must move existing marks and downstream trace spans.");
        require(shifted.undo_residue_location()->id==1 && shifted.undo_residue_location()->start==3,
                "Undo should reveal the original edited block.");
        shifted.undo();
        require(shifted.redo_residue_location()->start==6 && shifted.partition_range(2).start==4,
                "Redo should reveal the moved block.");
        shifted.redo();
        require(shifted.partition_range(2).start==7,"Redo should move the original boundary.");
        shifted.undo();
        require(shifted.slide({2},0,3,3)==3 && shifted.partition_range(2).start==6 &&
                shifted.undo_residue_location()->id==2,"A slide should consume available open gaps before growing, and retain the edited row.");
        shifted.undo();
        shifted.replace(2,2,0,"A");
        require(shifted.undo_residue_location()->id==2 && shifted.undo_residue_location()->start==2,
                "Padding earlier rows must not redirect undo to the first row.");
    }
    {
        auto filtered=result.subset({1,2,3});
        auto draft=filtered.subset({1,2,3});
        draft.reorder_partitions({2,1});
        std::vector<SequenceId> excluded;
        const auto managed=preview_partition_coverage(draft,2,&excluded);
        require(managed.samples.size()==1 && excluded==std::vector<SequenceId>{2,3},
                "Manage partitions must identify the matching stable IDs.");
        filtered.adopt_partition_layout(draft,excluded);
        require(filtered.rows().size()==1 && filtered.partitions().front().id==2,"Apply coverage filter and layout together.");
        filtered.undo();
        require(filtered.rows().size()==3 && filtered.partitions().front().id==1,"Undo must restore the whole prior layout.");
        filtered.redo();
        require(filtered.rows().size()==1 && filtered.partitions().front().id==2,"Redo must reapply coverage filter and layout.");
    }

    std::ostringstream fasta;
    write_fasta(fasta,result);
    require(fasta.str()==">A\nAC-TGCT\n>B\nAC-----\n>C\n----G-T\n","FASTA padding crossed a partition boundary.");
    require(partition_scheme(result.partitions(),RowKind::Nucleotide,PartitionFormat::Raxml)=="DNA, ITS = 1-4\nDNA, LSU = 5-7\n",
            "Scheme coordinates disagree with FASTA.");
    require(result.sequence(1).traceSpans.size()==2 && !result.sequence(2).traceSpans.size(),
            "Expected two independent trace links.");
    const auto hit=select_motif(result,"TG",{true,false,false});
    require(hit.empty(),"Motif was found across a partition boundary.");
    result.mark_cells(1,{{4,5}});
    reject([&]{result.replace(1,3,2,"AA");});
    result.replace(1,2,0,"C");
    require(result.partition_range(2).start==5 && result.sequence(1).symbols.text()=="ACC~TGCT",
            "Insert did not shift the intact LSU partition.");
    require(result.sequence(1).traceSpans[1].start==5 && result.sequence(1).traceSpans[1].link==lsuTrace,
            "Insert modified an adjacent trace.");
    require(result.sequence(1).cellMarks==std::vector<CellRange>{{5,6}},"Insert did not move column marks.");
    result.undo();
    require(result.partition_range(2).start==4 && result.sequence(1).cellMarks==std::vector<CellRange>{{4,5}},
            "Undo did not restore layout and marks.");
    result.redo();
    auto saved=roundtrip(result);
    require(saved.partitions()==result.partitions() && saved.sequence(1).traceSpans.size()==2,
            "Reopening lost partition or trace metadata.");
    saved.reorder_partitions({2,1});
    require(saved.sequence(1).symbols.text()=="GCTACC~T" && saved.sequence(1).traceSpans.front().start==0,
            "Reorder did not carry trace evidence with its columns.");
    saved.split_partition(1,"LSU first","LSU last");
    require(saved.sequence(1).traceSpans.size()==3 &&
            saved.sequence(1).traceSpans[0].link->original==saved.sequence(1).traceSpans[1].link->original,
            "Split did not divide mapping while sharing its original signal.");
    saved.clear_partitions();
    require(saved.partitions().empty() && roundtrip(saved).sequence(1).traceSpans.size()==3,
            "Clear partitioning dropped trace spans.");
    saved.replace(1,4,1,"A");
    require(saved.sequence(1).traceSpans.size()==3,"Ordinary writing dropped independent trace links.");

    result.set_edit_partition_scope(1);
    result.transform({1},Document::Transform::ReverseComplement);
    require(result.sequence(1).traceSpans.front().link->reversed && result.sequence(1).traceSpans.back().link==lsuTrace,
            "Reverse complement crossed a partition boundary.");
    result.add_partition_records(2,{{"D","TCA"}},result.rows().size());
    require(result.rows().back().symbols.text()=="~~~~~TCA","Added sequence was not gap-padded in other partitions.");
    result.add_partition_records(2,{{"B","TACTA"}},result.rows().size(),true);
    require(result.rows().size()==4 && result.partition_range(2).width==5 &&
            result.sequence(2).symbols.text().ends_with("TACTA"),
            "Adding a longer matching sequence failed to grow and fill the empty segment.");
    result.undo();
    require(result.partition_range(2).width==3 && result.sequence(2).symbols.text().ends_with("~~~"),
            "Undo did not restore the empty segment and scheme width.");
    result.clear_partition_segments(2,{1});
    require(result.sequence(1).traceSpans.size()==1 && result.sequence(1).symbols.text().ends_with("~~~"),
            "Clearing one segment changed another trace or retained data.");
    result.undo();
    auto settings=result.partition_translation(2);
    settings.frame=2;result.set_partition_translation(2,settings);
    TranslationScan translation(result,settings,{},result.partition_range(2));
    while (!translation.step(result)) {}
    for (const auto& codon : translation.result().map.codons)
        require(codon.first()>=result.partition_range(2).start,"Translation crossed the partition boundary.");
    {
        const auto scheme=parse_partition_scheme("#NEXUS\nBEGIN SETS;\n[comment] charset 'exon 2'=5-.;\n"
            "CHARSET 'exon 1'=1-2,3-4; END;",7);
        require(scheme.size()==2&&scheme[0].name=="exon 1"&&scheme[1].width==3,
                "NEXUS import sorts ranges by their alignment positions and combines adjacent intervals.");
        for (const auto format:{PartitionFormat::Nexus,PartitionFormat::Raxml,PartitionFormat::RaxmlNg})
            require(parse_partition_scheme(partition_scheme(scheme,RowKind::Nucleotide,format),7).size()==2,
                    "Each exported partition format is accepted on import.");
        reject([&]{parse_partition_scheme("DNA, codon = 1-7\\3",7);});
        reject([&]{parse_partition_scheme("DNA, scattered = 1-2, 4-7",7);});
        reject([&]{parse_partition_scheme("DNA, first = 1-4\nDNA, second = 4-7",7);});
        reject([&]{parse_partition_scheme("DNA, first = 1-2\nDNA, second = 4-7",7);});
        reject([&]{parse_partition_scheme("DNA, first = 1-8",7);});

        Document imported;
        const auto evidence=trace("ACGTACG");
        imported.load({{"specimen","ACGTACG",RowKind::Nucleotide,evidence}});
        imported.mark_cells(1,{{3,5,0xff558844}});
        imported.replace_partition_scheme(scheme);
        require(imported.sequence(1).traceSpans.size()==2&&
                imported.sequence(1).traceSpans.front().link->original==evidence->original,
                "Import creates a layout and preserves independent trace spans.");
        imported.replace_partition_scheme(parse_partition_scheme("DNA, head = 1-2\nDNA, tail = 3-7",7));
        const auto& row=imported.sequence(1);
        require(imported.partitions()[1].name=="tail"&&row.symbols.text()=="ACGTACG"&&
                row.traceSpans.size()==3&&row.traceSpans.back().link->original==evidence->original&&
                std::all_of(row.cellMarks.begin(),row.cellMarks.end(),[](const auto& mark){return mark.color==0xff558844;}),
                "Replacing a layout preserves column order, color marks and trace evidence.");
        imported.undo();
        require(imported.partitions()[0].name=="exon 1"&&imported.sequence(1).traceSpans.size()==2,
                "One undo restores the old scheme and its trace spans.");
    }
    Document joined;
    joined.load({{"one","A~~TG~AC"},{"two","A~~~~CCC"}});
    joined.split_partition(5,"first","second");
    Document pasted;
    const auto copied=joined.subset({1,2});
    pasted.insert_document(copied,0);
    require(pasted.partitions()==copied.partitions() && pasted.rows().size()==2,"Paste adopts partitions");
    pasted.undo();
    require(pasted.partitions().empty() && pasted.rows().empty(),"Undo removes pasted layout and sequences");
    pasted.redo();
    require(pasted.partitions()==copied.partitions() && pasted.rows().size()==2,"Redo restores pasted layout");
    pasted.split_partition(1,"a","b");
    reject([&]{pasted.insert_document(copied,0);});
    const auto plan=plan_sequence_merge(joined,{1,2},{});
    require(plan.symbols.size()==8&&plan.gapConflicts==0,
            "Partitioned merge treated terminal gaps as internal across a boundary.");
    const auto consensus=apply_sequence_merge(joined,plan,"merged");
    require(joined.sequence(consensus).symbols.text()==plan.symbols&&joined.partitions().size()==2,
            "The merged row retains the full partition layout.");
    joined.undo();
    joined.set_all_gaps_locked(true);
    require(joined.sequence(1).symbols.text()=="A--TG-AC"&&joined.sequence(2).symbols.text()=="A----CCC",
            "The lock snapshot updates every partition.");
    joined.undo();
    require(joined.sequence(1).symbols.text()=="A~~TG~AC","Undo restores all gap states in one step.");
    require(joined.slide({1},0,1,1,true)==1&&joined.sequence(1).symbols.text()=="~A~~TG~AC",
            "Rigid downstream slide preserves spacing and moves the next partition intact.");
    joined.undo();
    std::cout<<"Concatenation, partition transactions, traces and session format verified.\n";
    return 0;
} catch (const std::exception& error) {
    std::cerr<<error.what()<<'\n';
    return 1;
}
