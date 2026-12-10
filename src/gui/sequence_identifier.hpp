#pragma once
#include <QString>
#include <optional>

namespace kleiotide {
struct IdentifierRange {
    qsizetype start=0,length=0;
};
inline std::optional<IdentifierRange> identifier_range(const QString& name,int separator,
                                                        const QString& literal,int field) {
    if (field<0 || (separator==2 && literal.isEmpty())) return {};
    if (separator==0) {
        qsizetype start=0;
        while (start<name.size()) {
            while (start<name.size() && name[start].isSpace()) ++start;
            const auto first=start;
            while (start<name.size() && !name[start].isSpace()) ++start;
            if (start>first && field--==0) return IdentifierRange{first,start-first};
        }
        return {};
    }
    const auto delimiter=separator==1?QString("_"):literal;
    qsizetype start=0;
    for (int i=0;i<field;++i) {
        const auto boundary=name.indexOf(delimiter,start);
        if (boundary<0) return {};
        start=boundary+delimiter.size();
    }
    auto end=name.indexOf(delimiter,start);
    if (end<0) end=name.size();
    while (start<end && name[start].isSpace()) ++start;
    while (end>start && name[end-1].isSpace()) --end;
    if (start==end) return {};
    return IdentifierRange{start,end-start};
}
inline QString identifier_text(const QString& name,int separator,const QString& literal,int field) {
    const auto range=identifier_range(name,separator,literal,field);
    return range?name.mid(range->start,range->length):QString{};
}
}
