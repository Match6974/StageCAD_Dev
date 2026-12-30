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

/// @copydoc CadObject::clone
std::unique_ptr<CadObject> DimensionObject::clone() const
{
    return std::make_unique<DimensionObject>(*this);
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
        || m_geometry.points.size() < 2 || m_geometry.segmentIds.size() != m_geometry.points.size() - 1
        || m_geometry.format.decimals < 0 || m_geometry.format.decimals > 6) return false;
    // ids: 寸法内で点と区間に割り当て済みの識別子。
    QSet<QUuid> ids;
    // point: 入力順に保持された測定点。
    for (const auto &point : m_geometry.points) {
        if (point.id.isNull() || ids.contains(point.id) || !ShapeData::validPoint(point.positionMm)
            || !ShapeData::validPoint(point.positionMm + position())) return false;
        ids.insert(point.id);
    }
    // id: 区間の安定した識別子。
    for (const auto &id : m_geometry.segmentIds) {
        if (id.isNull() || ids.contains(id)) return false;
        ids.insert(id);
    }
    return true;
}

/// @copydoc dimensionPath
QPainterPath dimensionPath(const DimensionGeometry &geometry, double scale)
{
    // strokes: 寸法線と実寸換算された補助線の中心パス。
    QPainterPath strokes;
    if (geometry.points.size() < 2) return strokes;
    // line: 測定軸に直角な方向の絶対配置（実寸mm）。
    const double line = dimensionLinePosition(geometry.axis, geometry.points.front().positionMm,
                                             geometry.points.back().positionMm, geometry.offsetMm);
    // intersection: 測定点を寸法線に投影する処理。
    const auto intersection = [&](QPointF point) {
        return geometry.axis == DimensionAxis::Horizontal ? QPointF(point.x(), line) : QPointF(line, point.y());
    };
    // result: 面として選択可能な寸法線、端点マーカー、文字を含む描画パス。
    QPainterPath result;
    result.setFillRule(Qt::WindingFill);
    // point: 区間間で一度だけ描画する共有測定点。
    for (const auto &point : geometry.points) {
        // extension: 交点の前後を含む補助線（実寸mm）。
        const auto extension = dimensionExtension(geometry.axis, point.positionMm, line, 1, 1.5, scale,
                                                  point.extensionSign);
        if (!extension.isNull()) {
            strokes.moveTo(extension.p1());
            strokes.lineTo(extension.p2());
        }
        result.addEllipse(intersection(point.positionMm), 0.6 * scale, 0.6 * scale);
    }
    // index: 区間ごとの寸法線と測定値を描画する終点位置。
    for (std::size_t index = 1; index < geometry.points.size(); ++index) {
        // first/last: この区間の測定点（実寸mm）。
        const QPointF first = geometry.points[index - 1].positionMm;
        const QPointF last = geometry.points[index].positionMm;
        strokes.moveTo(intersection(first));
        strokes.lineTo(intersection(last));

        // label: 内部座標に影響を与えない整形済みの値と注記。
        const auto label = formatDimension(dimensionDistance(geometry.axis, first, last), geometry.format);
        // content: 数値と注記を表示順に連結した文字列。
        const QString content = label.value.isEmpty() ? label.note
            : label.note.isEmpty() ? label.value : label.value + QLatin1Char('\n') + label.note;
        if (content.isEmpty() || !qobject_cast<QGuiApplication *>(QCoreApplication::instance())) continue;
        // text: StageCAD標準の用紙10ptの文字を区間中央に配置する。
        const auto text = makeTextGeometry(content, 10, {},
            TextHorizontalAlignment::Center, TextVerticalAlignment::Bottom);
        if (!text) continue;
        // transform: 1emの文字を実寸へ拡大し、用紙1mmの間隔を置く。
        QTransform transform;
        const QPointF anchor = intersection((first + last) / 2) + QPointF(0, scale);
        transform.translate(anchor.x(), anchor.y());
        const double emMm = 10 * (25.4 / 72.0) * scale;
        transform.scale(emMm, emMm);
        result.addPath(transform.map(text->unitPath));
    }
    // stroker: 用紙上で一定の線幅を持つ描画面を作る。
    QPainterPathStroker stroker;
    stroker.setWidth(0.18 * scale);
    result.addPath(stroker.createStroke(strokes));
    return result;
}
