#include "core/translation.hpp"
#include <algorithm>
#include <cctype>
#include <limits>
#include <set>
#include <stdexcept>
namespace kleiotide {
namespace {
char upper(char c){return c>='a'&&c<='z'?static_cast<char>(c-'a'+'A'):c;}
unsigned bits(char c){switch(upper(c)){case 'A':return 1;case 'C':return 2;case 'G':return 4;case 'T':case 'U':return 8;case 'R':return 5;case 'Y':return 10;case 'S':return 6;case 'W':return 9;case 'K':return 12;case 'M':return 3;case 'B':return 14;case 'D':return 13;case 'H':return 11;case 'V':return 7;case 'N':case '?':return 15;default:return 0;}}
unsigned aaindex(char c){c=upper(c);return c=='*'?26:c>='A'&&c<='Z'?static_cast<unsigned>(c-'A'):23;}
}
void validate_genetic_code(const GeneticCode& c){if(c.name.empty()||c.name.size()>1024||c.aminoAcids.size()!=64||!std::all_of(c.aminoAcids.begin(),c.aminoAcids.end(),[](char a){return std::string_view("ACDEFGHIKLMNPQRSTVWY*").find(a)!=std::string_view::npos;}))throw std::invalid_argument("A genetic code needs a name and 64 standard amino-acid/stop assignments in TCAG order.");}
GeneticCode selected_genetic_code(const TranslationSettings& s){return s.code==0&&s.custom?*s.custom:genetic_code(s.code);}
void validate_translation_settings(const TranslationSettings& s){if(s.frame<1||s.frame>3||s.regions.size()>100000)throw std::invalid_argument("Invalid reading frame or coding annotation count.");if(s.custom)validate_genetic_code(*s.custom);if(s.code==0){if(!s.custom)throw std::invalid_argument("Missing custom genetic code.");validate_genetic_code(*s.custom);}else (void)genetic_code(s.code);std::size_t end=0;for(auto r:s.regions){if(!r.width||r.start<end||r.phase>3||r.start>1073741824||r.width>1073741824-r.start)throw std::invalid_argument("Invalid coding annotation.");end=r.start+r.width;}}
unsigned coding_phase(const TranslationSettings& s,std::size_t c){auto i=std::upper_bound(s.regions.begin(),s.regions.end(),c,[](auto p,const auto& r){return p<r.start;});if(i!=s.regions.begin()){--i;if(c-i->start<i->width)return i->phase?static_cast<unsigned>((i->phase-1+c-i->start)%3+1):0;}return static_cast<unsigned>((c+3-(s.frame-1))%3+1);}
TranslationSettings annotate_coding(TranslationSettings s,std::size_t start,std::size_t width,int phase){if(!width||start>1073741824||width>1073741824-start||phase< -1||phase>3)throw std::invalid_argument("Invalid coding selection.");std::vector<CodingRegion> out;const auto end=start+width;for(auto r:s.regions){if(r.start+r.width<=start||r.start>=end){out.push_back(r);continue;}if(r.start<start)out.push_back({r.start,start-r.start,r.phase});if(r.start+r.width>end)out.push_back({end,r.start+r.width-end,r.phase?static_cast<unsigned>((r.phase-1+end-r.start)%3+1):0});}if(phase>=0)out.push_back({start,width,static_cast<unsigned>(phase)});std::sort(out.begin(),out.end(),[](auto a,auto b){return a.start<b.start;});s.regions=std::move(out);validate_translation_settings(s);return s;}

std::string translation_mask(const TranslationSettings& settings,std::size_t columns){
    validate_translation_settings(settings);if(columns>1073741824)throw std::length_error("Alignment too wide for an annotation mask.");
    std::string mask(columns,'#');for(std::size_t c=0;c<columns;++c){auto p=coding_phase(settings,c);if(p)mask[c]=static_cast<char>('0'+p);}return mask;
}
TranslationSettings annotate_from_mask(TranslationSettings settings,std::string_view mask,std::size_t columns){
    if(columns>1073741824||mask.size()>columns)throw std::invalid_argument("The mask is longer than the alignment.");
    settings.regions.clear();
    for(std::size_t c=0;c<columns;++c){const char symbol=c<mask.size()?mask[c]:'#';const unsigned phase=symbol>='1'&&symbol<='3'?static_cast<unsigned>(symbol-'0'):0;
        if(!settings.regions.empty()){auto& previous=settings.regions.back();const auto expected=previous.phase?static_cast<unsigned>((previous.phase-1+previous.width)%3+1):0;
            if(expected==phase){++previous.width;continue;}}
        if(settings.regions.size()==100000)throw std::invalid_argument("The mask exceeds the limit of 100000 annotation regions.");
        settings.regions.push_back({c,1,phase});
    }
    validate_translation_settings(settings);return settings;
}
CodonLookup::CodonLookup(const GeneticCode& code){validate_genetic_code(code);constexpr unsigned mask[]={8,2,1,4};for(unsigned a=0;a<16;++a)for(unsigned b=0;b<16;++b)for(unsigned c=0;c<16;++c){CodonCall call;const auto at=(a<<8)|(b<<4)|c;if(!a&&!b&&!c)call={'~',CodonGap};else if(!a||!b||!c)call={'X',static_cast<unsigned char>(PartialGap|UnknownAA)};else{char first=0;bool different=false,stop=false,sense=false,context=false;for(unsigned i=0;i<4;++i)if(a&mask[i])for(unsigned j=0;j<4;++j)if(b&mask[j])for(unsigned k=0;k<4;++k)if(c&mask[k]){auto n=i*16+j*4+k;char aa=code.aminoAcids[n];if(!first)first=aa;different|=aa!=first;stop|=aa=='*';sense|=aa!='*';context|=(code.contextStops&(std::uint64_t(1)<<n))!=0;}call.amino=different?'X':first;call.flags=static_cast<unsigned char>((different?UnknownAA:0)|(stop?(sense?PossibleStop:DefiniteStop):0)|(context?ContextStop:0));}calls_[at]=call;}}
CodonCall CodonLookup::translate(char a,char b,char c)const{return calls_[(bits(a)<<8)|(bits(b)<<4)|bits(c)];}
CodonMapBuilder::CodonMapBuilder(std::size_t n,TranslationSettings s):settings_(std::move(s)){validate_translation_settings(settings_);if(n>1073741824)throw std::length_error("Alignment too wide for translation.");map_.at.assign(n,-1);map_.phases.resize(n);map_.partial.resize(n);}
void CodonMapBuilder::finish_pending(bool boundary){
    if(pending_.empty())return;
    if(boundary){ProteinSpan span{};span.cells=static_cast<unsigned>(pending_.size());for(unsigned i=0;i<span.cells;++i){span.columns[i]=pending_[i];map_.at[pending_[i]]=static_cast<std::int32_t>(map_.codons.size());}map_.codons.push_back(span);}
    else{for(auto c:pending_)map_.partial[c]=1;++map_.phaseErrors;}
    pending_.clear();
}
bool CodonMapBuilder::step(std::size_t budget){if(finished_)return true;while(budget--&&next_<map_.at.size()){const auto c=next_++;const auto p=coding_phase(settings_,c);map_.phases[c]=static_cast<unsigned char>(p);if(!p)continue;if(!started_&&p!=1){map_.partial[c]=1;leading_=true;continue;}if(p==1){if(!started_&&leading_)++map_.boundaryFragments;started_=true;finish_pending(false);pending_.push_back(c);}else if(p==pending_.size()+1){pending_.push_back(c);if(pending_.size()==3){ProteinSpan span{{pending_[0],pending_[1],pending_[2]},3};for(auto x:pending_)map_.at[x]=static_cast<std::int32_t>(map_.codons.size());map_.codons.push_back(span);pending_.clear();}}else{finish_pending(false);map_.partial[c]=1;++map_.phaseErrors;}}if(next_==map_.at.size()){finish_pending(true);if(!started_&&leading_)++map_.boundaryFragments;finished_=true;}return finished_;}
void AAProfile::add(char c){++total;++counts[aaindex(c)];}
std::uint32_t amino_acid_color(char a){
    switch(upper(a)){
    case 'A':return 0x99b5f5;case 'I':return 0x7896db;case 'L':return 0x6285d0;
    case 'M':return 0x8aa1e8;case 'F':return 0x456bb7;case 'W':return 0x3658a0;case 'V':return 0xa8c4f5;
    case 'K':return 0xf01505;case 'R':return 0xd32232;case 'O':return 0xb83a22;
    case 'D':return 0xab37ab;case 'E':return 0xca66ca;
    case 'N':return 0x129b22;case 'Q':return 0x4cad37;case 'S':return 0x6ec859;case 'T':return 0x2bbe72;
    case 'C':return 0xee9494;case 'U':return 0xd77878;
    case 'G':return 0xf09048;case 'P':return 0xc0c000;
    case 'H':return 0x139493;case 'Y':return 0x55bdbb;
    case 'B':return 0x8d7d8d;case 'Z':return 0x9c869c;case 'J':return 0x777f92;
    case 'X':return 0x777777;case '?':return 0x929292;
    case '*':return 0xc62828;default:return 0;
    }
}
const TranslationRow* TranslationResult::row(SequenceId id)const{for(const auto& r:rows)if(r.id==id)return &r;return nullptr;}
TranslationScan::TranslationScan(const Document& d,TranslationSettings s,std::vector<SequenceId> ids,
                                 std::optional<Document::ColumnRange> scope)
    :builder_(scope?scope->width:d.columns(),s),lookup_(selected_genetic_code(s)),scope_(scope){
    if (scope && (scope->start>d.columns() || scope->width>d.columns()-scope->start))
        throw std::out_of_range("Translation selection exceeds the alignment.");
    result_.content=d.content_id();
    result_.settings=std::move(s);
    if (ids.empty()) {
        for (const auto& row:d.rows()) if (row.kind==RowKind::Nucleotide) ids_.push_back(row.id);
    } else {
        std::set<SequenceId> unique;
        for (auto id:ids) if (d.sequence(id).kind==RowKind::Nucleotide && unique.insert(id).second) ids_.push_back(id);
    }
}
bool TranslationScan::step(const Document& d,std::size_t budget){if(d.content_id()!=result_.content)throw std::runtime_error("Alignment changed during translation.");if(complete_)return true;if(!built_){if(!builder_.step(budget))return false;result_.map=builder_.result();
        if (scope_) {
            auto& map=result_.map;
            for (auto& codon:map.codons)
                for (unsigned i=0;i<codon.cells;++i) codon.columns[i]+=scope_->start;
            map.at.insert(map.at.begin(),scope_->start,-1);map.at.resize(d.columns(),-1);
            map.phases.insert(map.phases.begin(),scope_->start,0);map.phases.resize(d.columns());
            map.partial.insert(map.partial.begin(),scope_->start,0);map.partial.resize(d.columns());
        }
        result_.profiles.resize(result_.map.codons.size());for(auto id:ids_)result_.rows.push_back({id,{}});built_=true;}while(budget&&row_<ids_.size()){auto& out=result_.rows[row_];const auto& text=d.sequence(ids_[row_]).symbols.text();if(codon_==result_.map.codons.size()){++row_;codon_=0;continue;}const auto& span=result_.map.codons[codon_];auto at=[&](unsigned i){return i>=span.cells?'N':span.columns[i]<text.size()?text[span.columns[i]]:'~';};bool gaps=true;for(unsigned i=0;i<span.cells;++i)gaps&=is_gap(at(i));auto call=gaps?CodonCall{'~',CodonGap}:lookup_.translate(at(0),at(1),at(2));out.calls.push_back(call);result_.profiles[codon_].add(call.amino);result_.stops+=(call.flags&DefiniteStop)!=0;result_.possible+=(call.flags&PossibleStop)!=0;result_.context+=(call.flags&ContextStop)!=0;result_.unknown+=(call.flags&UnknownAA)!=0;result_.partialGaps+=(call.flags&PartialGap)!=0;++codon_;--budget;}complete_=row_==ids_.size();return complete_;}
const ProteinSpan* protein_span(const Sequence& r,std::size_t c){if(!r.protein||r.protein->spans.empty())return nullptr;const auto& ss=r.protein->spans;auto i=std::upper_bound(ss.begin(),ss.end(),c,[](auto col,const auto& s){return col<s.first();});if(i==ss.begin())return nullptr;--i;return c<=i->last()?&*i:nullptr;}
bool complete_protein_selection(const Sequence& r,std::size_t s,std::size_t n){if(!r.protein||r.protein->spans.empty())return true;for(auto c:{s,s+n})if(c&&protein_span(r,c-1)&&protein_span(r,c-1)->last()>=c)return false;return true;}
void validate_protein_layout(const Sequence& r){if(!r.protein){if(r.representation!=RowRepresentation::AlignedSymbols)throw std::invalid_argument("Missing protein layout.");return;}if(r.kind!=RowKind::Protein||r.trace)throw std::invalid_argument("Protein metadata requires a protein sequence without a trace.");validate_translation_settings(r.protein->settings);if(r.protein->spans.empty()){if(r.representation==RowRepresentation::CodonSpans&&!std::all_of(r.symbols.text().begin(),r.symbols.text().end(),is_gap))throw std::invalid_argument("Missing protein tokens.");return;}if(r.representation!=RowRepresentation::CodonSpans)throw std::invalid_argument("Missing codon span representation.");std::size_t end=0;for(const auto& span:r.protein->spans){if(span.cells<1||span.cells>3||span.first()<end||span.last()>=r.symbols.size())throw std::invalid_argument("Invalid protein span.");for(unsigned j=1;j<span.cells;++j)if(span.columns[j]<=span.columns[j-1])throw std::invalid_argument("Invalid protein span order.");if(!is_gap(r.symbols.text()[span.first()])&&span.cells!=3)throw std::invalid_argument("Codon-spaced amino acids require three mapped coding cells.");end=span.last()+1;}std::size_t next=0;for(std::size_t c=0;c<r.symbols.size();++c){if(next<r.protein->spans.size()&&c==r.protein->spans[next].first()){++next;continue;}if(!is_gap(r.symbols.text()[c]))throw std::invalid_argument("Amino acids must be stored at protein span anchors.");}}
void normalize_legacy_protein(Record& record){
    if(record.representation!=RowRepresentation::CodonSpans)return;
    Sequence check{0,record.name,SequenceBuffer(record.symbols,record.kind),record.kind,record.trace,record.representation,record.groupId,record.protein};
    validate_protein_layout(check); // Validate the legacy representation before flattening it.
    for(const auto& span:record.protein->spans){const char aa=record.symbols[span.first()];if(is_gap(aa))continue;record.symbols[span.first()]='~';record.symbols[span.columns[span.cells/2]]=aa;}
    auto provenance=std::make_shared<ProteinLayout>();provenance->sourceId=record.protein->sourceId;provenance->sourceFingerprint=record.protein->sourceFingerprint;provenance->sourceState=record.protein->sourceState;provenance->sourceName=record.protein->sourceName;provenance->settings=record.protein->settings;record.protein=std::move(provenance);record.representation=RowRepresentation::AlignedSymbols;
}
std::string logical_protein(const Sequence& r){if(r.representation!=RowRepresentation::CodonSpans)return r.symbols.text();std::string out;for(const auto& s:r.protein->spans)out+=r.symbols.text()[s.first()];return out;}
std::uint64_t sequence_fingerprint(const Sequence& r){std::uint64_t h=14695981039346656037ULL;for(unsigned char c:r.symbols.text()){h^=c;h*=1099511628211ULL;}return h;}
const AAProfile* ProteinProfiles::profile(const Sequence& r,std::size_t c)const{if(r.representation==RowRepresentation::CodonSpans){auto s=protein_span(r,c);if(!s)return nullptr;auto i=spanned.find(s->columns);return i==spanned.end()?nullptr:&i->second;}return c<ordinary.size()?&ordinary[c]:nullptr;}
ProteinProfileScan::ProteinProfileScan(const Document& d):content_(d.content_id()){profiles_.ordinary.resize(d.columns());for(const auto& r:d.rows())if(r.kind==RowKind::Protein){if(r.representation==RowRepresentation::CodonSpans)++profiles_.spannedRows;else ++profiles_.ordinaryRows;}}
bool ProteinProfileScan::step(const Document& d,std::size_t budget){if(content_!=d.content_id())throw std::runtime_error("Alignment changed during protein coloring.");while(budget&&row_<d.rows().size()){const auto& r=d.rows()[row_];if(r.kind!=RowKind::Protein){++row_;column_=0;continue;}if(r.representation==RowRepresentation::CodonSpans){if(column_>=r.protein->spans.size()){++row_;column_=0;continue;}const auto& s=r.protein->spans[column_++];profiles_.spanned[s.columns].add(r.symbols.text()[s.first()]);}else{if(column_>=profiles_.ordinary.size()){++row_;column_=0;continue;}profiles_.ordinary[column_].add(column_<r.symbols.size()?r.symbols.text()[column_]:'~');++column_;}--budget;}complete_=row_==d.rows().size();return complete_;}
TranslatedRecords translated_records(const Document& d,const TranslationResult& t,bool compact){if(t.content!=d.content_id())throw std::invalid_argument("Translation preview is out of date.");if(t.map.phaseErrors)throw std::invalid_argument("Coding phases are inconsistent. Correct the annotations or translate using the reading frame only.");if(t.map.codons.empty()||t.rows.empty())throw std::invalid_argument("No nucleotide codons to translate.");TranslatedRecords out;std::set<std::string> names;for(const auto& r:d.rows())names.insert(r.name);for(const auto& row:t.rows){const auto& source=d.sequence(row.id);std::string base=source.name+"_TRANSLATED",name=base;for(unsigned n=2;names.contains(name);++n)name=base+"_"+std::to_string(n);names.insert(name);auto layout=std::make_shared<ProteinLayout>();layout->sourceId=row.id;layout->sourceName=source.name;layout->sourceFingerprint=sequence_fingerprint(source);layout->sourceState=d.state_id();layout->settings=t.settings;std::string text;if(compact){for(auto c:row.calls)text+=c.amino;}else{text.assign(d.columns(),'~');for(std::size_t i=0;i<row.calls.size();++i)text[t.map.codons[i].columns[t.map.codons[i].cells/2]]=row.calls[i].amino;}out.records.push_back({name,text,RowKind::Protein,{},RowRepresentation::AlignedSymbols,source.groupId,layout});out.sources.push_back(row.id);}return out;}
}
namespace kleiotide {
std::size_t protein_storage_bytes(const std::shared_ptr<const ProteinLayout>& p){return p?sizeof(ProteinLayout)+p->spans.size()*sizeof(ProteinSpan)+p->sourceName.size()+p->settings.regions.size()*sizeof(CodingRegion)+(p->settings.custom?sizeof(GeneticCode)+p->settings.custom->name.size()+64:0):0;}
void Document::set_translation_settings(TranslationSettings settings){validate_translation_settings(settings);if(settings==translation_)return;Command c;c.cost=sizeof(Command)+sizeof(TranslationPatch)+(settings.regions.size()+translation_.regions.size())*sizeof(CodingRegion);c.edits.emplace_back(TranslationPatch{std::move(settings)});execute(std::move(c));}
std::vector<SequenceId> Document::insert_translations(std::vector<Record> records,const std::vector<SequenceId>& sources){if(records.size()!=sources.size())throw std::invalid_argument("Translated rows/source mismatch.");std::vector<std::pair<std::size_t,std::size_t>> positions;std::set<SequenceId> unique;for(std::size_t i=0;i<sources.size();++i){(void)sequence(sources[i]);if(!unique.insert(sources[i]).second)throw std::invalid_argument("Repeated translation source.");auto it=std::find_if(rows_.begin(),rows_.end(),[&](const auto& r){return r.id==sources[i];});positions.emplace_back(static_cast<std::size_t>(it-rows_.begin())+1,i);}auto rows=make_rows(std::move(records));std::vector<SequenceId> ids;for(const auto& r:rows)ids.push_back(r.id);std::sort(positions.rbegin(),positions.rend());Command c;c.cost=sizeof(Command);for(auto [pos,index]:positions){std::vector<Sequence> one;one.push_back(std::move(rows[index]));c.cost+=sizeof(RowSplice)+sizeof(Sequence)+one[0].symbols.size()+one[0].name.size()+protein_storage_bytes(one[0].protein);c.edits.emplace_back(RowSplice{pos,0,1,{},std::move(one)});}if(!c.edits.empty())execute(std::move(c));return ids;}
void Document::replace_protein(SequenceId id,std::size_t start,std::size_t count,std::string_view aa){replace(id,start,count,aa);}
}
