#pragma once
#include "gui/residue_style.hpp"
#include <QWidget>
#include <functional>
#include <optional>
class QPushButton;
namespace kleiotide {
class ResidueColorEditor final : public QWidget {
public:
    explicit ResidueColorEditor(QWidget* parent=nullptr);
    const CustomResidueColors& colors() const { return colors_; }
    void set_colors(const CustomResidueColors& colors);
    std::function<void()> colors_changed;
private:
    CustomResidueColors colors_=default_residue_colors();
    std::array<QPushButton*,custom_palette_symbols.size()> swatches_{};
};
class AminoColorEditor final : public QWidget {
public:
    AminoColorEditor(QWidget* parent,std::function<void(const AminoResidueColors&)> apply);
    const AminoResidueColors& colors() const { return colors_; }
    void set_colors(const AminoResidueColors& colors);
private:
    AminoResidueColors colors_=default_amino_colors();
    std::array<QPushButton*,amino_palette_symbols.size()> swatches_{};
};
std::optional<CustomResidueColors> choose_residue_colors(QWidget*,CustomResidueColors);
}
