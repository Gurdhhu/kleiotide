#include "gui/preview_table.hpp"

#include <QEvent>
#include <QHeaderView>
#include <QScopedValueRollback>
#include <QSortFilterProxyModel>
#include <QTableView>
#include <QTimer>
#include <algorithm>
#include <vector>

namespace kleiotide {
namespace {

class PreviewColumns final : public QObject {
public:
    PreviewColumns(QTableView* table, std::initializer_list<ColumnWidth> widths)
        : QObject(table), table_(table), header_(table->horizontalHeader()),
          widths_(widths), adjusted_(widths.size()), proportional_(widths.size()==0) {
        header_->setStretchLastSection(false);
        header_->setSectionResizeMode(QHeaderView::Interactive);
        header_->setResizeContentsPrecision(-1);
        table_->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        table_->setWordWrap(false);
        table_->viewport()->installEventFilter(this);

        const auto fill=std::find(widths_.begin(),widths_.end(),ColumnWidth::Fill);
        if(fill!=widths_.end())fill_=int(fill-widths_.begin());

        connect(header_,&QHeaderView::sectionResized,this,[this](int column,int,int width){
            if(updating_ || !initialized_ || header_->isSectionHidden(column))return;
            if(proportional_) {
                const int available=std::max(header_->sectionSizeHint(0)+header_->sectionSizeHint(1),
                                             table_->viewport()->width());
                firstShare_=double(column==0?width:available-width)/available;
                fit();
                return;
            }
            if(column==fill_)fillOffset_=width-fill_width();
            else if(column<int(adjusted_.size()))adjusted_[column]=true;
            fit();
        });

        refresh_.setSingleShot(true);
        connect(&refresh_,&QTimer::timeout,this,[this]{set_defaults();});
        auto* model=table_->model();
        connect(model,&QAbstractItemModel::modelReset,this,[this]{refresh_.start();});
        const bool fitValues=std::find(widths_.begin(),widths_.end(),ColumnWidth::Contents)!=widths_.end();
        if(fitValues) {
            connect(model,&QAbstractItemModel::rowsInserted,this,[this]{refresh_.start();});
            connect(model,&QAbstractItemModel::rowsRemoved,this,[this]{refresh_.start();});
            connect(model,&QAbstractItemModel::dataChanged,this,[this]{refresh_.start();});
        }
        refresh_.start();
    }

protected:
    bool eventFilter(QObject*,QEvent* event) override {
        if(event->type()==QEvent::Resize && initialized_)fit();
        return false;
    }

private:
    int fill_width() const {
        return table_->viewport()->width()-header_->length()+table_->columnWidth(fill_);
    }

    void fit() {
        if(updating_)return;
        const QScopedValueRollback guard(updating_,true);
        if(proportional_) {
            if(header_->count()!=2)return;
            const int firstMinimum=header_->sectionSizeHint(0),secondMinimum=header_->sectionSizeHint(1);
            const int width=std::max(firstMinimum+secondMinimum,table_->viewport()->width());
            const int first=std::clamp(qRound(width*firstShare_),firstMinimum,width-secondMinimum);
            table_->setColumnWidth(0,first);
            table_->setColumnWidth(1,width-first);
        } else if(fill_>=0 && fill_<header_->count()) {
            table_->setColumnWidth(fill_,std::max(header_->sectionSizeHint(fill_),fill_width()+fillOffset_));
        }
    }

    void set_defaults() {
        table_->ensurePolished();
        {
            const QScopedValueRollback guard(updating_,true);
            for(int c=0;c<std::min(header_->count(),int(widths_.size()));++c) {
                if(adjusted_[c] || header_->isSectionHidden(c))continue;
                const int heading=header_->sectionSizeHint(c);
                switch(widths_[c]) {
                case ColumnWidth::Fill:break;
                case ColumnWidth::Contents:table_->resizeColumnToContents(c);break;
                case ColumnWidth::Heading:table_->setColumnWidth(c,heading);break;
                case ColumnWidth::DoubleHeading:table_->setColumnWidth(c,2*heading);break;
                case ColumnWidth::TripleHeading:table_->setColumnWidth(c,3*heading);break;
                case ColumnWidth::PaddedHeading:table_->setColumnWidth(c,heading+20);break;
                }
            }
        }
        initialized_=true;
        fit();
    }

    QTableView* table_;
    QHeaderView* header_;
    std::vector<ColumnWidth> widths_;
    std::vector<bool> adjusted_;
    QTimer refresh_;
    const bool proportional_;
    bool updating_=false;
    bool initialized_=false;
    int fill_=-1;
    int fillOffset_=0;
    double firstShare_=.5;
};
}

void size_preview_columns(QTableView* table, std::initializer_list<ColumnWidth> widths) {
    new PreviewColumns(table,widths);
}

void size_rename_columns(QTableView* table) {
    new PreviewColumns(table,{});
}

void size_blast_columns(QTableView* table,bool local) {
    using enum ColumnWidth;
    if(local) {
        size_preview_columns(table,{Contents,Contents,Contents,Heading,Contents,PaddedHeading,
                                    Heading,Heading,Heading,Heading,Heading,Heading,Heading,Heading,
                                    Heading,Heading});
    } else {
        size_preview_columns(table,{Contents,Contents,Contents,Heading,Contents,Contents,Heading,
                                    PaddedHeading,Heading,Heading,Heading,Heading,Heading,Heading,
                                    Heading,Heading,Heading,Heading,Heading,Heading,Heading,Contents});
    }
}

QSortFilterProxyModel* sort_preview_table(QTableView* table) {
    auto* proxy=new QSortFilterProxyModel(table);
    proxy->setSourceModel(table->model());
    proxy->setSortCaseSensitivity(Qt::CaseInsensitive);
    table->setModel(proxy);
    table->horizontalHeader()->setSortIndicator(-1,Qt::AscendingOrder);
    table->setSortingEnabled(true);
    return proxy;
}

}
