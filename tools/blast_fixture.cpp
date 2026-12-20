#include <QCoreApplication>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <iostream>

int main(int argc,char** argv) {
    QCoreApplication app(argc,argv);
    const auto args=app.arguments();
    if(args.contains("-version-full") || args.contains("-version")) {
        std::cout<<"blastn: controlled-fixture (not installed BLAST+)\n"
                 <<"blastp: controlled-fixture (not installed BLAST+)\n";
        return 0;
    }
    if(args.contains("fixture_stall")) {
        std::cerr<<"Controlled client: waiting without output"<<std::endl;
        return app.exec();
    }

    const int query=args.indexOf("-query");
    const bool remote=args.contains("-remote");
    if(query<0 || query+1>=args.size() || (!remote && !args.contains("-db")) ||
       !args.contains("-outfmt"))return 2;
    QFile file(args[query+1]);
    if(!file.open(QIODevice::ReadOnly))return 3;

    const QString accession=remote?"TEST.1":"kseq_1";
    QString id,sequence;
    QJsonArray reports;
    const auto emitReport=[&]{
        if(id.isEmpty())return;
        const auto length=sequence.size();
        const QJsonObject hsp{{"bit_score",99},{"evalue",1e-15},{"identity",length},
            {"align_len",length},{"query_from",1},{"query_to",length},
            {"hit_from",1},{"hit_to",length},{"gaps",0}};
        const QJsonObject description{{"accession",accession},{"title","Toolkit fixture"}};
        const QJsonObject hit{{"description",QJsonArray{description}},{"hsps",QJsonArray{hsp}}};
        const QJsonObject search{{"query_title",id},{"query_len",length},{"hits",QJsonArray{hit}}};
        const QJsonObject results{{"search",search}},report{{"results",results}};
        reports.append(QJsonObject{{"report",report}});
    };
    for(const auto& line:QString::fromLatin1(file.readAll()).split('\n')) {
        if(line.startsWith('>')) {
            emitReport();
            id=line.mid(1);
            sequence.clear();
        } else sequence+=line.trimmed();
    }
    emitReport();
    std::cout<<QJsonDocument(QJsonObject{{"BlastOutput2",reports}}).toJson().constData();
    return 0;
}
