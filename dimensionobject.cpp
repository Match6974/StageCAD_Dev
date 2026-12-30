/**
 * @file dimensionobject.cpp
 * @brief 寸法図形を文書の所有・復元経路に接続する。
 */
#include "dimensionobject.h"
#include "textlayout.h"
#include <QGuiApplication>
#include <QPainterPathStroker>

#include <QSet>
#include <cmath>

/// @copydoc DimensionObject::DimensionObject
DimensionObject::DimensionObject(const ShapeData &data)
    : CadObject(data), m_geometry(std::get<DimensionGeometry>(data.geometryMm))
{
}

/// @copydoc CadObject::localPath
QPainterPath DimensionObject::localPath(double scale) const
{
    return dimensionPath(m_geometry, scale);
}

/// @copydoc LinearDimensionObject::LinearDimensionObject
LinearDimensionObject::LinearDimensionObject(const ShapeData &data) : DimensionObject(data) {}

/// @copydoc CadObject::clone
std::unique_ptr<CadObject> LinearDimensionObject::clone() const
{
    return std::make_unique<LinearDimensionObject>(*this);
}

/// @copydoc ChainDimensionObject::ChainDimensionObject
ChainDimensionObject::ChainDimensionObject(const ShapeData &data) : DimensionObject(data) {}

/// @copydoc CadObject::clone
std::unique_ptr<CadObject> ChainDimensionObject::clone() const
{
    return std::make_unique<ChainDimensionObject>(*this);
}

/// @copydoc CadObject::snapshot
ShapeData DimensionObject::snapshot() const
{
    return makeSnapshot(m_geometry);
}

/// @copydoc CadObject::hasValidGeometry
bool DimensionObject::hasValidGeometry(double scale) const
{
    if (!std::isfinite(scale) || scale <= 0 || !std::isfinite(m_geometry.offsetMm)
        || m_geometry.points.size() < 2 || (!m_geometry.chain && m_geometry.points.size() != 2)
        || m_geometry.segmentIds.size() != m_geometry.points.size() - 1
        || m_geometry.format.decimals < 0 || m_geometry.format.decimals > 6
        || !std::isfinite(m_geometry.markerSizeMm.value_or(0)) || m_geometry.markerSizeMm.value_or(0) < 0) return false;
    // validExtension: 用紙上の補助線間隔と突出量は有限の非負値に限る。
    const auto validExtension = [](const DimensionExtensionOverride &extension) {
        const double gap = extension.gapMm.value_or(0);
        const double projection = extension.projectionMm.value_or(0);
        return std::isfinite(gap) && gap >= 0 && std::isfinite(projection) && projection >= 0;
    };
    if (!validExtension(m_geometry.extension) || !ShapeData::validPoint(m_geometry.text.offsetMm)) return false;
    // ids: 寸法内で点と区間に割り当て済みの識別子。
    QSet<QUuid> ids;
    // point: 入力順に保持された測定点。
    for (const auto &point : m_geometry.points) {
        if (point.id.isNull() || ids.contains(point.id) || !ShapeData::validPoint(point.positionMm)
            || !ShapeData::validPoint(point.positionMm + position()) || !validExtension(point.extension)) return false;
        ids.insert(point.id);
    }
    // id: 区間の安定した識別子。
    for (const auto &id : m_geometry.segmentIds) {
        if (id.isNull() || ids.contains(id)) return false;
        ids.insert(id);
    }
    return true;
}

namespace {
/// @brief 描画中に規格版から取得する既定値。距離は用紙mm。
struct PresetStyle
{
    double fontPt; // 文字サイズ（pt）。
    double markerMm; // 端点の丸半径または矢印長（用紙mm）。
    double gapMm; // 補助線開始間隔（用紙mm）。
    double projectionMm; // 補助線突出量（用紙mm）。
    bool arrow; // 矢印を使用する場合はtrue。
    bool dotted; // 補助線を点線にする場合はtrue。
    DimensionTextRotation rotation; // 寸法文字の規格既定方向。
};

/// @brief v1の固定規格。JIS風・ISO風の数値は試作版の暫定値。
/// @param preset 適用された版付きプリセット。
PresetStyle styleFor(DimensionPreset preset)
{
    switch (preset) {
    case DimensionPreset::JisStyleV1: return {10, 2.5, 1, 1.5, true, false, DimensionTextRotation::Along};
    case DimensionPreset::IsoStyleV1: return {10, 3, 1.5, 2, true, false, DimensionTextRotation::Along};
    case DimensionPreset::StageCadV1: return {10, 0.6, 1, 1.5, false, true, DimensionTextRotation::Horizontal};
    }
    Q_UNREACHABLE();
}
}

/// @copydoc dimensionPath
QPainterPath dimensionPath(const DimensionGeometry &geometry, double scale)
{
    // strokes/dotted: 通常線と点線の補助線を別々に構築する。
    QPainterPath strokes, dotted;
    if (geometry.points.size() < 2 || !std::isfinite(scale) || scale <= 0) return strokes;
    // style: 保存されたプリセット版から取得した外観。
    auto style = styleFor(geometry.preset);
    style.arrow = geometry.arrowMarker.value_or(style.arrow);
    style.markerMm = geometry.markerSizeMm.value_or(style.markerMm);
    // line: 測定軸に直角な方向の配置（実寸mm）。
    const double line = dimensionLinePosition(geometry.axis, geometry.points.front().positionMm,
                                             geometry.points.back().positionMm, geometry.offsetMm);
    // axis/normal: 測定軸と直角方向のCAD単位ベクトル。
    const QPointF axis = geometry.axis == DimensionAxis::Horizontal ? QPointF(1,0) : QPointF(0,1);
    const QPointF normal = geometry.axis == DimensionAxis::Horizontal ? QPointF(0,1) : QPointF(1,0);
    // intersection: 測定点を寸法線へ投影する処理。
    const auto intersection = [&](QPointF point) {
        return geometry.axis == DimensionAxis::Horizontal ? QPointF(point.x(), line) : QPointF(line, point.y());
    };
    // result: 線幅と字形を含む塗りつぶし用の描画範囲。
    QPainterPath result;
    result.setFillRule(Qt::WindingFill);
    // point: 補助線を一度だけ描画する共有測定点。
    for (const auto &point : geometry.points) {
        if (point.extension.visible.value_or(geometry.extension.visible.value_or(true))) {
            // gap/projection: 個別・共通・規格の順に選んだ用紙寸法。
            const double gap = point.extension.gapMm.value_or(geometry.extension.gapMm.value_or(style.gapMm));
            const double projection = point.extension.projectionMm.value_or(geometry.extension.projectionMm.value_or(style.projectionMm));
            // extension: 交点の前後を含む補助線（実寸mm）。
            const auto extension = dimensionExtension(geometry.axis, point.positionMm, line, gap, projection,
                                                      scale, point.extensionSign);
            if (!extension.isNull()) {
                const bool useDots = point.extension.dotted.value_or(geometry.extension.dotted.value_or(style.dotted));
                // path: 点線と実線のどちらかに補助線を追加する。
                auto &path = useDots ? dotted : strokes;
                path.moveTo(extension.p1());
                path.lineTo(extension.p2());
            }
        }
        if (!style.arrow) result.addEllipse(intersection(point.positionMm), style.markerMm * scale, style.markerMm * scale);
    }
    // index: 区間の終点位置。
    for (std::size_t index = 1; index < geometry.points.size(); ++index) {
        // first/last: この区間の測定点（実寸mm）。
        const QPointF first = geometry.points[index - 1].positionMm;
        const QPointF last = geometry.points[index].positionMm;
        // start/end: 寸法線へ投影された区間端点（実寸mm）。
        const QPointF start = intersection(first), end = intersection(last);
        strokes.moveTo(start);
        strokes.lineTo(end);
        if (style.arrow) {
            // direction: 端点から区間内側を指す単位方向。
            const QPointF direction = QPointF::dotProduct(axis, end - start) < 0 ? -axis : axis;
            // length: 矢印の用紙寸法を換算した実寸mm。
            const double length = style.markerMm * scale;
            // side: 矢印の半幅ベクトル（実寸mm）。
            const QPointF side = normal * (length * 0.22);
            result.addPolygon(QPolygonF{start, start + direction * length + side, start + direction * length - side, start});
            result.addPolygon(QPolygonF{end, end - direction * length - side, end - direction * length + side, end});
        }

        // label: 表示設定だけを使って整形した測定値と注記。
        const auto label = formatDimension(dimensionDistance(geometry.axis, first, last), geometry.format);
        // content: 数値と注記を表示順に連結した文字列。
        const QString content = label.value.isEmpty() ? label.note
            : label.note.isEmpty() ? label.value : label.value + QLatin1Char('\n') + label.note;
        if (content.isEmpty() || !qobject_cast<QGuiApplication *>(QCoreApplication::instance())) continue;
        // individual: 区間専用の文字外観。プレビューには区間IDがない。
        const auto individual = index <= geometry.segmentIds.size()
            ? geometry.segmentText.constFind(geometry.segmentIds[index - 1]) : geometry.segmentText.cend();
        // appearance: 区間に明示設定があれば使用する。
        const auto appearance = individual == geometry.segmentText.cend() ? geometry.text : individual.value();
        // rotation/flipped: 個別、共通、規格値の順で解決した回転と反転。
        const auto rotation = appearance.rotation.value_or(geometry.text.rotation.value_or(style.rotation));
        const bool flipped = appearance.flipped.value_or(geometry.text.flipped.value_or(false));
        // rotated: 縦寸法に沿う場合にのみ文字を回転する。
        const bool rotated = geometry.axis == DimensionAxis::Vertical && rotation != DimensionTextRotation::Horizontal;
        // top: 回転後の文字ブロックの上向き。横書きならCADの+Y。
        const QPointF top = rotated ? QPointF(-1,0) : QPointF(0,1);
        // side: 縦文字・横文字の読み方向に応じて表示側を選ぶ。
        const QPointF side = geometry.axis == DimensionAxis::Vertical && !rotated ? QPointF(1,0) : top;
        // anchor: 区間中央に用紙上の位置補正と文字間隔を加える。
        const QPointF anchor = (start + end) / 2
            + (axis * appearance.offsetMm.x() + normal * appearance.offsetMm.y() + side * (flipped ? -1 : 1)) * scale;
        // text: 文字の配置側へ外接ボックスが延びる文字ブロック。
        const auto text = makeTextGeometry(content, style.fontPt, {}, TextHorizontalAlignment::Center,
            flipped ? TextVerticalAlignment::Top : TextVerticalAlignment::Bottom);
        if (!text) continue;
        // transform: 1emの文字を実寸に換算して配置する。
        QTransform transform;
        transform.translate(anchor.x(), anchor.y());
        if (rotated) transform.rotate(90);
        const double emMm = style.fontPt * (25.4 / 72.0) * scale;
        transform.scale(emMm, emMm);
        result.addPath(transform.map(text->unitPath));
    }
    // stroker: 用紙上で一定の線幅を持つ描画面を作る。
    QPainterPathStroker stroker;
    stroker.setWidth(0.18 * scale);
    result.addPath(stroker.createStroke(strokes));
    // 点線の総延長が大きい場合は、点線を維持しながら空白間隔を広げる。
    const double paperLength = dotted.length() / scale;
    if (paperLength <= 5000) stroker.setDashPattern(Qt::DotLine);
    else stroker.setDashPattern({1, 2 * paperLength / 5000});
    result.addPath(stroker.createStroke(dotted));
    return result;
}
