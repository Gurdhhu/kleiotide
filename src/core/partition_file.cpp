#include "core/concatenation.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <stdexcept>
#include <unordered_set>

namespace kleiotide {
namespace {
bool space(char c) { return std::isspace(static_cast<unsigned char>(c))!=0; }
std::string_view trim(std::string_view text) {
    while (!text.empty()&&space(text.front())) text.remove_prefix(1);
    while (!text.empty()&&space(text.back())) text.remove_suffix(1);
    return text;
}
bool starts_with_word(std::string_view text,std::string_view word) {
    return text.size()>=word.size() &&
        std::equal(word.begin(),word.end(),text.begin(),[](char a,char b){
            return a==std::tolower(static_cast<unsigned char>(b));
        }) && (text.size()==word.size()||space(text[word.size()]));
}

struct FilePartition { std::string name;std::size_t first,last; };

FilePartition read_definition(std::string_view definition,std::size_t columns) {
    std::string name;
    definition=trim(definition);
    if (!definition.empty()&&(definition.front()=='\''||definition.front()=='"')) {
        const auto quote=definition.front();
        definition.remove_prefix(1);
        bool closed=false;
        while (!definition.empty()) {
            const auto next=definition.front();
            definition.remove_prefix(1);
            if (next!=quote) { name+=next;continue; }
            if (!definition.empty()&&definition.front()==quote) {
                definition.remove_prefix(1);name+=quote;
            } else { closed=true;break; }
        }
        if (!closed) throw std::invalid_argument("Unterminated quoted partition name.");
        definition=trim(definition);
    } else {
        const auto equals=definition.find('=');
        name=trim(definition.substr(0,equals));
        definition=equals==std::string_view::npos?std::string_view{}:definition.substr(equals);
    }
    if (trim(name).empty()||name.find_first_of("\t\r\n")!=std::string::npos||name.find('\0')!=std::string::npos||
        definition.empty()||definition.front()!='=')
        throw std::invalid_argument("Expected a partition name followed by = and its column coordinates.");
    definition.remove_prefix(1);
    definition=trim(definition);
    const auto fail=[&](std::string_view reason){
        throw std::invalid_argument("Partition \""+name+"\": "+std::string(reason));
    };
    const auto integer=[&](bool allowEnd=false){
        definition=trim(definition);
        if (definition.empty()) fail("expected a column number.");
        if (allowEnd&&definition.front()=='.') { definition.remove_prefix(1);return columns; }
        std::size_t value=0;
        const auto parsed=std::from_chars(definition.data(),definition.data()+definition.size(),value);
        if (parsed.ec!=std::errc{}||!value) fail("expected a positive column number or step.");
        definition.remove_prefix(parsed.ptr-definition.data());
        return value;
    };

    std::vector<std::pair<std::size_t,std::size_t>> ranges;
    while (!definition.empty()) {
        const auto first=integer();
        auto last=first;
        definition=trim(definition);
        if (!definition.empty()&&definition.front()=='-') {
            definition.remove_prefix(1);last=integer(true);
        }
        if (first>last||last>columns) fail("range falls outside the current alignment or is reversed.");
        definition=trim(definition);
        if (!definition.empty()&&(definition.front()=='\\'||definition.front()=='/')) {
            definition.remove_prefix(1);
            if (const auto step=integer();step>1) {
                if (last-first>=step) fail("uses non-adjacent columns (a step greater than one). Kleiotide requires one continuous block per partition.");
                last=first;
            }
        }
        ranges.emplace_back(first,last);
        definition=trim(definition);
        if (!definition.empty()&&definition.front()==',') {
            definition.remove_prefix(1);definition=trim(definition);
            if (definition.empty()) fail("expected a range after the comma.");
        }
    }
    if (ranges.empty()) fail("contains no column coordinates.");
    std::sort(ranges.begin(),ranges.end());
    auto last=ranges.front().second;
    for (std::size_t i=1;i<ranges.size();++i) {
        if (ranges[i].first<=last) fail("has overlapping column ranges.");
        if (ranges[i].first-last!=1) fail("uses non-adjacent columns. Kleiotide requires one continuous block per partition.");
        last=ranges[i].second;
    }
    return {std::move(name),ranges.front().first,last};
}

void read_nexus(std::string_view text,std::size_t columns,std::vector<FilePartition>& output) {
    std::string statement;
    char quote=0;
    unsigned depth=0;
    for (std::size_t i=0;i<text.size();++i) {
        const auto c=text[i];
        if (depth) {
            if (c=='[') ++depth;
            else if (c==']') --depth;
        } else if (quote) {
            statement+=c;
            if (c==quote) {
                if (i+1<text.size()&&text[i+1]==quote) statement+=text[++i];
                else quote=0;
            }
        } else if (c=='[') {
            ++depth;statement+=' ';
        } else if (c=='\''||c=='"') {
            quote=c;statement+=c;
        } else if (c==';') {
            const auto command=trim(statement);
            if (starts_with_word(command,"charset"))
                output.push_back(read_definition(command.substr(7),columns));
            statement.clear();
        } else statement+=c;
    }
    if (depth||quote||!trim(statement).empty())
        throw std::invalid_argument("Unterminated NEXUS statement, comment or quoted name.");
}
}

std::vector<Partition> parse_partition_scheme(std::string_view text,std::size_t columns) {
    if (!columns) throw std::invalid_argument("Open a nonempty alignment before importing a partition file.");
    if (text.starts_with("\xef\xbb\xbf")) text.remove_prefix(3);
    text=trim(text);
    std::vector<FilePartition> parsed;
    if (starts_with_word(text,"#nexus")) read_nexus(text.substr(6),columns,parsed);
    else if (starts_with_word(text,"begin")||starts_with_word(text,"charset")) read_nexus(text,columns,parsed);
    else while (!text.empty()) {
        const auto newline=text.find('\n');
        auto line=trim(text.substr(0,newline));
        text=newline==std::string_view::npos?std::string_view{}:text.substr(newline+1);
        if (line.empty()||line.front()=='#') continue;
        const auto equals=line.find('=');
        const auto comma=line.find(',');
        if (comma==std::string_view::npos||comma>equals||trim(line.substr(0,comma)).empty())
            throw std::invalid_argument("Expected RAxML or RAxML-NG lines such as DNA, gene = 1-600, or a NEXUS CHARSET file.");
        parsed.push_back(read_definition(line.substr(comma+1),columns));
    }
    if (parsed.empty()) throw std::invalid_argument("No partition definitions were found.");
    std::sort(parsed.begin(),parsed.end(),[](const auto& a,const auto& b){return a.first<b.first;});
    std::vector<Partition> partitions;
    std::unordered_set<std::string> names;
    std::size_t end=0;
    for (auto& part:parsed) {
        if (!names.insert(part.name).second)
            throw std::invalid_argument("Duplicate partition name: "+part.name);
        if (part.first<=end) throw std::invalid_argument("Partitions overlap at "+part.name+".");
        if (part.first-end!=1) throw std::invalid_argument("Some alignment columns are unassigned. The partition file must cover every column once.");
        partitions.push_back({partitions.size()+1,std::move(part.name),part.last-part.first+1,{}});
        end=part.last;
    }
    if (end!=columns) throw std::invalid_argument("The partition file ends before the alignment. It must cover every column once.");
    return partitions;
}
}
