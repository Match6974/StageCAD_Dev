/**
 * @file dimensionpanel.cpp
 * @brief 寸法の表示・編集を文書の一括履歴へ接続する。
 */
#include "dimensionpanel.h"
#include "drawingdocument.h"
#include "shapeselectionmodel.h"
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QLocale>
#include <cmath>
#include <algorithm>

DimensionPanel::DimensionPanel(DrawingDocument *document, ShapeSelectionModel *selection, QWidget *parent)
    : QGroupBox(tr("寸法線"), parent), m_document(document), m_selection(selection),
      m_form(new QFormLayout(this)), m_summary(new QLabel(this)), m_error(new QLabel(this)),
      m_point(new QComboBox(this)), m_interval(new QComboBox(this))
{
    setObjectName("dimensionProperties");
    m_form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    m_form->addRow(m_summary);
    addField(tr("寸法規格"), [](const auto &g) { return int(g.preset); },
             [](auto &g, const auto &v) { g.preset = DimensionPreset(v.toInt()); },
             {tr("StageCAD標準"), tr("JIS風（暫定）"), tr("ISO風（暫定）")});
    auto *reset = new QPushButton(tr("規格の初期値に戻す"), this);
    reset->setObjectName("resetDimensionAppearance");
    m_form->addRow(reset);
    connect(reset, &QPushButton::clicked, this, [this] {
        edit([](auto &g) {
            g.extension = {};
            g.arrowMarker.reset();
            g.markerSizeMm.reset();
            g.text = {};
            g.segmentText.clear();
            for (auto &point : g.points) point.extension = {};
        });
    });
    addField(tr("端点形状"), [](const auto &g) {
        return g.arrowMarker ? 1 + int(*g.arrowMarker) : 0;
    }, [](auto &g, const auto &v) {
        g.arrowMarker = v.toInt() ? std::optional{v.toInt() == 2} : std::nullopt;
    }, {tr("規格に従う"), tr("丸"), tr("矢印")});
    addField(tr("端点寸法 (用紙mm)"), [](const auto &g) {
        return g.markerSizeMm ? QVariant(*g.markerSizeMm) : QVariant(QString());
    }, [](auto &g, const auto &v) {
        g.markerSizeMm = v.isValid() ? std::optional{v.toDouble()} : std::nullopt;
    }, {}, true, false, true);
    addField(tr("表示単位"), [](const auto &g) { return int(g.format.unit); },
             [](auto &g, const auto &v) { g.format.unit = DimensionUnit(v.toInt()); }, {"mm", "cm", "m"});
    addField(tr("小数点以下"), [](const auto &g) { return g.format.decimals; },
             [](auto &g, const auto &v) { g.format.decimals = v.toInt(); }, {"0","1","2","3","4","5","6"});
    const QStringList switches{tr("非表示"), tr("表示")};
    addField(tr("寸法値"), [](const auto &g) { return g.format.showValue; },
             [](auto &g, const auto &v) { g.format.showValue = v.toBool(); }, switches);
    addField(tr("単位記号"), [](const auto &g) { return g.format.showUnit; },
             [](auto &g, const auto &v) { g.format.showUnit = v.toBool(); }, switches);
    addField(tr("接頭辞"), [](const auto &g) { return g.format.prefix; },
             [](auto &g, const auto &v) { g.format.prefix = v.toString(); });
    addField(tr("接尾辞"), [](const auto &g) { return g.format.suffix; },
             [](auto &g, const auto &v) { g.format.suffix = v.toString(); });
    addField(tr("注記"), [](const auto &g) { return g.format.note; },
             [](auto &g, const auto &v) { g.format.note = v.toString(); });
    auto *deltaX = new QLineEdit(this);
    auto *deltaY = new QLineEdit(this);
    m_form->addRow(tr("ΔX (mm)"), deltaX);
    m_form->addRow(tr("ΔY (mm)"), deltaY);
    auto *applyMove = new QPushButton(tr("相対移動を適用"), this);
    m_form->addRow(applyMove);
    const auto applyDelta = [this, deltaX, deltaY] {
        QPointF delta;
        for (auto *field : {deltaX, deltaY}) {
            if (!field->isEnabled() || field->text().trimmed().isEmpty()) continue;
            bool ok = false;
            const double value = QLocale().toDouble(field->text(), &ok);
            if (!ok || !std::isfinite(value)) {
                m_error->setText(tr("有効な数値を入力してください。"));
                return;
            }
            if (field == deltaX) delta.setX(value);
            else delta.setY(value);
        }
        if (!delta.isNull()) move(delta);
    };
    connect(applyMove, &QPushButton::clicked, this, applyDelta);
    connect(deltaX, &QLineEdit::returnPressed, this, applyDelta);
    connect(deltaY, &QLineEdit::returnPressed, this, applyDelta);
    m_refreshFields.append([deltaX, deltaY](const auto &values) {
        for (auto *field : {deltaX, deltaY}) {
            field->setEnabled(std::any_of(values.begin(), values.end(), [&](const auto &g) {
                return (g.axis == DimensionAxis::Vertical) == (field == deltaX) ||
                    std::none_of(g.points.begin(), g.points.end(), [](const auto &point) { return point.reference.has_value(); });
            }));
            field->clear();
        }
    });
    addField(tr("オフセット (mm)"), [](const auto &g) { return g.offsetMm; },
             [](auto &g, const auto &v) { g.offsetMm = v.toDouble(); }, {}, true);
    auto *intervalRow = new QWidget(this);
    auto *intervalLayout = new QHBoxLayout(intervalRow);
    intervalLayout->setContentsMargins(0, 0, 0, 0);
    intervalLayout->addWidget(m_interval);
    for (const int step : {-1, 1}) {
        auto *button = new QPushButton(step < 0 ? tr("前") : tr("次"), intervalRow);
        intervalLayout->addWidget(button);
        connect(button, &QPushButton::clicked, this, [this, step] {
            m_interval->setCurrentIndex(std::clamp(m_interval->currentIndex() + step, 0, m_interval->count() - 1));
        });
    }
    m_form->addRow(tr("文字設定の適用先"), intervalRow);
    m_form->addRow(tr("測定点"), m_point);
    connect(m_interval, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    connect(m_point, &QComboBox::currentIndexChanged, this, [this] { refresh(); });
    const auto readText = [this](const DimensionGeometry &g) {
        const int index = m_interval->currentIndex() - 1;
        return index < 0 ? g.text : g.segmentText.value(g.segmentIds.at(index));
    };
    const auto writeText = [this](DimensionGeometry &g) -> DimensionTextOverride & {
        const int index = m_interval->currentIndex() - 1;
        return index < 0 ? g.text : g.segmentText[g.segmentIds.at(index)];
    };
    addField(tr("文字回転"), [readText](const auto &g) {
        const auto rotation = readText(g).rotation;
        return rotation ? int(*rotation) + 1 : 0;
    }, [this, writeText](auto &g, const auto &v) {
        auto &text = writeText(g);
        text.rotation = v.toInt() ? std::optional{DimensionTextRotation(v.toInt() - 1)} : std::nullopt;
        if (m_interval->currentIndex() <= 0) for (auto &segment : g.segmentText) segment.rotation.reset();
    }, {tr("継承"), tr("横書き"), tr("寸法線に沿う"), tr("横・縦")});
    addField(tr("文字反転"), [readText](const auto &g) {
        const auto flipped = readText(g).flipped;
        return flipped ? 1 + int(*flipped) : 0;
    }, [this, writeText](auto &g, const auto &v) {
        writeText(g).flipped = v.toInt() ? std::optional{v.toInt() == 2} : std::nullopt;
        if (m_interval->currentIndex() <= 0) for (auto &segment : g.segmentText) segment.flipped.reset();
    }, {tr("継承"), tr("通常"), tr("反転")});
    for (bool parallel : {true, false}) {
        addField(parallel ? tr("文字位置・平行 (用紙mm)") : tr("文字位置・直角 (用紙mm)"),
                 [readText, parallel](const auto &g) {
                     const auto offset = readText(g).offsetMm;
                     return parallel ? offset.x() : offset.y();
                 }, [writeText, parallel](auto &g, const auto &v) {
                     auto &offset = writeText(g).offsetMm;
                     if (parallel) offset.setX(v.toDouble());
                     else offset.setY(v.toDouble());
                 }, {}, true, true);
    }
    for (bool x : {true, false}) {
        addField(x ? tr("測定点 X (mm)") : tr("測定点 Y (mm)"), [this, x](const auto &g) -> QVariant {
            const auto &point = g.points.at(m_point->currentIndex());
            if (point.reference) return {};
            return x ? point.positionMm.x() : point.positionMm.y();
        }, [this, x](auto &g, const auto &value) {
            auto &position = g.points.at(m_point->currentIndex()).positionMm;
            if (!value.isValid()) return;
            const auto data = m_document->shape(m_currentId);
            if (!data) return;
            if (x) position.setX(value.toDouble() - data->positionMm.x());
            else position.setY(value.toDouble() - data->positionMm.y());
        }, {}, true, true);
    }
    addField(tr("補助線"), [this](const auto &g) {
        const auto value = g.points.at(m_point->currentIndex()).extension.visible;
        return value ? 1 + int(*value) : 0;
    }, [this](auto &g, const auto &v) {
        g.points.at(m_point->currentIndex()).extension.visible = v.toInt()
            ? std::optional{v.toInt() == 2} : std::nullopt;
    }, {tr("継承"), tr("非表示"), tr("表示")}, false, true);
    addField(tr("補助線の線種"), [this](const auto &g) {
        const auto value = g.points.at(m_point->currentIndex()).extension.dotted;
        return value ? 1 + int(*value) : 0;
    }, [this](auto &g, const auto &v) {
        g.points.at(m_point->currentIndex()).extension.dotted = v.toInt()
            ? std::optional{v.toInt() == 2} : std::nullopt;
    }, {tr("継承"), tr("実線"), tr("点線")}, false, true);
    auto *autoPosition = new QPushButton(tr("文字を自動配置へ戻す"), this);
    m_form->addRow(autoPosition);
    connect(autoPosition, &QPushButton::clicked, this, [this, writeText] {
        edit([this, writeText](auto &g) {
            writeText(g).offsetMm = {};
            if (m_interval->currentIndex() <= 0) for (auto &segment : g.segmentText) segment.offsetMm = {};
        });
    });
    for (auto projection : {false, true}) {
        const auto member = projection ? &DimensionExtensionOverride::projectionMm : &DimensionExtensionOverride::gapMm;
        addField(projection ? tr("補助線突出量 (用紙mm)") : tr("補助線開始間隔 (用紙mm)"),
                 [this, member](const auto &g) {
                     const auto value = g.points.at(m_point->currentIndex()).extension.*member;
                     return value ? QVariant(*value) : QVariant(QString());
                 }, [this, member](auto &g, const auto &v) {
                     g.points.at(m_point->currentIndex()).extension.*member = v.isValid()
                         ? std::optional{v.toDouble()} : std::nullopt;
                 }, {}, true, true, true);
    }
    auto *unlink = new QPushButton(tr("測定点の連動を解除"), this);
    m_form->addRow(unlink);
    m_refreshFields.append([this, unlink](const auto &values) {
        unlink->setVisible(values.size() == 1);
        unlink->setEnabled(values.size() == 1 && values.front().points.at(m_point->currentIndex()).reference.has_value());
    });
    connect(unlink, &QPushButton::clicked, this, [this] {
        edit([this](auto &g) { g.points.at(m_point->currentIndex()).reference.reset(); });
    });
    m_form->addRow(m_error);
    connect(selection, &ShapeSelectionModel::selectionChanged, this, [this] { refresh(); });
    connect(document, &DrawingDocument::shapesCommitted, this, [this] { refresh(); });
    connect(document, &DrawingDocument::layersChanged, this, [this] { refresh(); });
    refresh();
}

void DimensionPanel::addField(const QString &title, Read read, Write write, const QStringList &choices,
                              bool numeric, bool single, bool optional)
{
    if (!choices.isEmpty()) {
        auto *editor = new QComboBox(this);
        editor->addItem(tr("複数の値"));
        editor->addItems(choices);
        m_form->addRow(title, editor);
        connect(editor, &QComboBox::activated, this, [this, write](int index) {
            if (index > 0) edit([&](auto &g) { write(g, index - 1); });
            else refresh();
        });
        m_refreshFields.append([this, editor, read, single](const auto &values) {
            m_form->setRowVisible(editor, !single || values.size() == 1);
            if (values.isEmpty() || (single && values.size() != 1)) return;
            const auto value = read(values.front());
            const bool same = std::all_of(values.begin(), values.end(), [&](const auto &g) { return read(g) == value; });
            editor->setCurrentIndex(same ? value.toInt() + 1 : 0);
        });
        return;
    }
    auto *editor = new QLineEdit(this);
    m_form->addRow(title, editor);
    connect(editor, &QLineEdit::editingFinished, this, [this, editor, write, numeric, optional] {
        if (!editor->isModified()) return;
        QVariant value = editor->text();
        if (numeric) {
            bool ok = false;
            const double number = QLocale().toDouble(editor->text(), &ok);
            if (optional && editor->text().trimmed().isEmpty()) value.clear();
            else if (ok && std::isfinite(number)) value = number;
            else {
                refresh();
                m_error->setText(tr("有効な数値を入力してください。"));
                return;
            }
        }
        edit([&](auto &g) { write(g, value); });
    });
    m_refreshFields.append([this, editor, read, single, numeric](const auto &values) {
        m_form->setRowVisible(editor, !single || values.size() == 1);
        if (values.isEmpty() || (single && values.size() != 1)) return;
        const auto value = read(values.front());
        const bool same = std::all_of(values.begin(), values.end(), [&](const auto &g) { return read(g) == value; });
        editor->setEnabled(value.isValid());
        editor->setPlaceholderText(!same ? tr("複数の値") : !value.isValid() ? tr("連動中") : QString());
        editor->setText(!same ? QString() : numeric && value.metaType().id() == QMetaType::Double
            ? QLocale().toString(value.toDouble(), 'g', 12) : value.toString());
        editor->setModified(false);
    });
}

QList<DimensionGeometry> DimensionPanel::dimensions() const
{
    QList<DimensionGeometry> result;
    if (!m_document || !m_selection) return result;
    for (const auto &id : m_selection->selectedIds()) {
        const auto data = m_document->shape(id);
        if (!data || !m_document->canEditShape(id)) return {};
        const auto *geometry = std::get_if<DimensionGeometry>(&data->geometryMm);
        if (!geometry) return {};
        auto world = *geometry;
        for (auto &point : world.points) point.positionMm += data->positionMm;
        result.append(std::move(world));
    }
    return result;
}

void DimensionPanel::refresh()
{
    const auto values = dimensions();
    setVisible(!values.isEmpty());
    if (values.isEmpty()) {
        emit detailHighlighted({}, {}, false);
        return;
    }
    m_error->clear();
    const bool single = values.size() == 1;
    m_form->setRowVisible(m_point, single);
    m_form->setRowVisible(m_interval->parentWidget(), single);
    const auto id = single ? m_selection->selectedIds().front() : QUuid();
    const auto &geometry = values.front();
    const QSignalBlocker pointGuard(m_point), intervalGuard(m_interval);
    const int pointIndex = id == m_currentId ? std::max(0, m_point->currentIndex()) : 0;
    const int intervalIndex = id == m_currentId ? std::max(0, m_interval->currentIndex()) : 0;
    m_currentId = id;
    m_point->clear();
    m_interval->clear();
    m_interval->addItem(tr("全区間"));
    if (single) {
        for (std::size_t index = 0; index < geometry.points.size(); ++index)
            m_point->addItem(tr("測定点 %1").arg(index + 1));
        for (std::size_t index = 0; index < geometry.segmentIds.size(); ++index) {
            const double distance = dimensionDistance(geometry.axis, geometry.points[index].positionMm,
                                                       geometry.points[index + 1].positionMm);
            m_interval->addItem(tr("区間 %1 (%2 mm)").arg(index + 1).arg(distance));
        }
        m_point->setCurrentIndex(std::min(pointIndex, m_point->count() - 1));
        m_interval->setCurrentIndex(std::min(intervalIndex, m_interval->count() - 1));
        const auto interval = std::max(0, m_interval->currentIndex() - 1);
        const double placement = dimensionLinePosition(geometry.axis, geometry.points.front().positionMm,
                                                       geometry.points.back().positionMm, geometry.offsetMm);
        auto projected = [placement, &geometry](QPointF point) {
            if (geometry.axis == DimensionAxis::Horizontal) point.setY(placement);
            else point.setX(placement);
            return point;
        };
        const QLineF highlighted = m_interval->currentIndex() == 0 ? QLineF()
            : QLineF(projected(geometry.points[interval].positionMm), projected(geometry.points[interval + 1].positionMm));
        emit detailHighlighted(geometry.points.at(m_point->currentIndex()).positionMm, highlighted, true);
        const auto &point = geometry.points.at(m_point->currentIndex());
        const auto linked = std::count_if(geometry.points.begin(), geometry.points.end(),
                                          [](const auto &candidate) { return candidate.reference.has_value(); });
        const auto state = !linked ? tr("非連動")
            : std::size_t(linked) == geometry.points.size() ? tr("連動") : tr("部分連動");
        m_summary->setText(tr("%1・%2 mm・%3\n測定点 %4 (%5, %6) mm")
            .arg(geometry.axis == DimensionAxis::Horizontal ? tr("水平") : tr("垂直"))
            .arg(dimensionDistance(geometry.axis, geometry.points[interval].positionMm, geometry.points[interval + 1].positionMm))
            .arg(state)
            .arg(point.reference ? tr("連動") : tr("非連動"))
            .arg(point.positionMm.x()).arg(point.positionMm.y()));
    } else {
        emit detailHighlighted({}, {}, false);
        m_summary->setText(tr("%1個の寸法線").arg(values.size()));
    }
    for (const auto &field : m_refreshFields) field(values);
}

void DimensionPanel::edit(const std::function<void(DimensionGeometry &)> &write)
{
    if (!m_selection || !m_document || dimensions().isEmpty()) return;
    const bool ok = m_document->editDimensions(m_selection->selectedIds(), write);
    refresh();
    if (!ok) m_error->setText(tr("寸法の設定を適用できません。"));
}

void DimensionPanel::move(QPointF delta)
{
    if (!m_selection || !m_document || dimensions().isEmpty()) return;
    const bool ok = m_document->translateShapes(m_selection->selectedIds(), delta);
    if (!ok) m_error->setText(tr("指定された量では移動できません。"));
}
