/**
 * @file objectproperties.cpp
 * @brief 図形固有の読み取り値と、文書に確定する編集候補を計算する。
 */
#include "objectproperties.h"
#include "drawingdocument.h"
#include "textlayout.h"

#include <algorithm>
#include <cmath>

namespace {
// kPi: 直線の角度表示・編集でラジアンと度を換算する円周率。
constexpr double kPi = 3.14159265358979323846;
/// @brief +X基準・反時計回りの直線角度を0〜360度で返す。
/// @param line 配置に依存しない方向を持つ実寸線分。
double lineAngle(const QLineF &line)
{
    // angle: atan2で求めた、正規化前の角度（度）。
    const double angle = std::atan2(line.dy(), line.dx()) * 180 / kPi;
    return angle < 0 ? angle + 360 : angle;
}
} // namespace

/// @copydoc PropertyProvider::values
QList<NumericProperty> PropertyProvider::values(const ShapeData &shape, PropertyContext context)
{
    // offset: ローカル形状に加える配置移動量（実寸mm）。
    const QPointF offset = shape.positionMm;
    switch (shape.kind()) {
    case ShapeKind::Line: {
        // line: 配置を反映した実寸端点。
        const QLineF line = std::get<QLineF>(shape.geometryMm).translated(offset);
        return {{PropertyId::StartX, line.x1()}, {PropertyId::StartY, line.y1()},
                {PropertyId::EndX, line.x2()}, {PropertyId::EndY, line.y2()},
                {PropertyId::Length, line.length()}, {PropertyId::Angle, lineAngle(line)}};
    }
    case ShapeKind::Circle: {
        // circle: 中心と半径、開始角・円弧角。
        const auto &circle = std::get<CircleGeometry>(shape.geometryMm);
        return {{PropertyId::CenterX, circle.centerMm.x() + offset.x()},
                {PropertyId::CenterY, circle.centerMm.y() + offset.y()},
                {PropertyId::Radius, circle.radiusMm}, {PropertyId::Diameter, 2 * circle.radiusMm},
                {PropertyId::ArcStart, circle.startAngleDeg}, {PropertyId::ArcSweep, circle.sweepAngleDeg}};
    }
    case ShapeKind::Rectangle: {
        // rectangle: 回転前の辺長を持つ図形。reference: 回転後の固定点（実寸mm）。
        const auto &rectangle = std::get<QRectF>(shape.geometryMm);
        const QPointF reference = shape.referencePoint(context.anchor);
        return {{PropertyId::OriginX, reference.x()}, {PropertyId::OriginY, reference.y()},
                {PropertyId::Width, rectangle.width()}, {PropertyId::Height, rectangle.height()},
                {PropertyId::RectangleAngle, shape.rectangleAngleDeg}};
    }
    case ShapeKind::Polygon: {
        // points: 頂点列。bounds: 実寸の外接範囲。reference: 選択基準点。
        const auto &points = std::get<QPolygonF>(shape.geometryMm);
        const QRectF bounds = shape.boundsMm();
        const QPointF reference = shape.referencePoint(context.anchor);
        // values: 選択頂点が無効な場合も表示できる共通項目。
        QList<NumericProperty> values{{PropertyId::OriginX, reference.x()},
            {PropertyId::OriginY, reference.y()}, {PropertyId::Width, bounds.width()},
            {PropertyId::Height, bounds.height()}};
        if (context.vertexIndex >= 0 && context.vertexIndex < points.size()) {
            // vertex: 選択頂点の配置済み実寸座標。
            const QPointF vertex = points.at(context.vertexIndex) + offset;
            values.append({PropertyId::VertexX, vertex.x()});
            values.append({PropertyId::VertexY, vertex.y()});
        }
        return values;
    }
    case ShapeKind::Dimension: return {};
    case ShapeKind::Text: {
        // anchor: 文字の揃えで決まる配置済みの実寸点。
        const QPointF anchor = std::get<TextGeometry>(shape.geometryMm).anchorMm + offset;
        return {{PropertyId::OriginX, anchor.x()}, {PropertyId::OriginY, anchor.y()}};
    }
    }
    return {};
}

/// @copydoc PropertyEditor::apply
PropertyEditResult PropertyEditor::apply(DrawingDocument &document, const ShapeData &shape,
                                         PropertyId id, double value, PropertyContext context)
{
    if (shape.kind() == ShapeKind::Dimension) return PropertyEditResult::Unsupported;
    if (!std::isfinite(value)) return PropertyEditResult::InvalidShape;
    if (shape.kind() != ShapeKind::Line) {
        // next: 未編集属性・精度・UUIDを保つ更新候補。失敗時は文書に渡さない。
        ShapeData next = shape;
        // fraction: 寸法・回転の前後で実寸座標を保持する選択基準。
        const QPointF fraction = context.anchor;
        // fixed: 寸法・角度変更前の基準点（実寸mm）。
        const QPointF fixed = next.referencePoint(fraction);
        if ((id == PropertyId::OriginX || id == PropertyId::OriginY) && next.kind() != ShapeKind::Circle) {
            next.positionMm += id == PropertyId::OriginX ? QPointF(value-fixed.x(),0) : QPointF(0,value-fixed.y());
        } else if (next.kind() == ShapeKind::Rectangle) {
            // rect: 辺長だけを編集する矩形候補。回転と配置は別に維持する。
            auto &rect = std::get<QRectF>(next.geometryMm);
            if (id == PropertyId::Width && value > 0) rect.setWidth(value);
            else if (id == PropertyId::Height && value > 0) rect.setHeight(value);
            else if (id == PropertyId::RectangleAngle) {
                next.rectangleAngleDeg = std::fmod(value,360); if (next.rectangleAngleDeg < 0) next.rectangleAngleDeg += 360;
            } else { return PropertyEditResult::InvalidDimension; }
            next.positionMm += fixed-next.referencePoint(fraction);
        } else if (next.kind() == ShapeKind::Circle) {
            // circle: 中心・寸法・開始角・円弧角を個別に編集する候補。
            auto &circle = std::get<CircleGeometry>(next.geometryMm);
            if (id == PropertyId::CenterX) circle.centerMm.setX(value-next.positionMm.x());
            else if (id == PropertyId::CenterY) circle.centerMm.setY(value-next.positionMm.y());
            else if ((id == PropertyId::Radius || id == PropertyId::Diameter) && value > 0) circle.radiusMm = id == PropertyId::Diameter ? value/2 : value;
            else if (id == PropertyId::ArcStart) { circle.startAngleDeg = std::fmod(value,360); if (circle.startAngleDeg < 0) circle.startAngleDeg += 360; }
            else if (id == PropertyId::ArcSweep && value > 0 && value <= 360) circle.sweepAngleDeg = value;
            else { return PropertyEditResult::InvalidArc; }
        } else if (next.kind() == ShapeKind::Polygon) {
            // points: 個別頂点または外接範囲の拡縮に使うローカル実寸頂点列。
            auto &points = std::get<QPolygonF>(next.geometryMm);
            if (id == PropertyId::VertexX && context.vertexIndex >= 0 && context.vertexIndex < points.size()) points[context.vertexIndex].setX(value-next.positionMm.x());
            else if (id == PropertyId::VertexY && context.vertexIndex >= 0 && context.vertexIndex < points.size()) points[context.vertexIndex].setY(value-next.positionMm.y());
            else if ((id == PropertyId::Width || id == PropertyId::Height) && value > 0) {
                // bounds: 拡縮前の実寸外接範囲。
                const QRectF bounds = next.boundsMm();
                // extent: 縦または横だけの倍率を計算する元の辺長（実寸mm）。
                const double extent = id == PropertyId::Width ? bounds.width() : bounds.height();
                if (extent <= 0) { return PropertyEditResult::ZeroExtent; }
                // point: 選択基準点の周りで拡縮する各頂点（ローカル実寸mm）。
                for (auto &point : points) {
                    if (id == PropertyId::Width) point.setX((point.x()+next.positionMm.x()-fixed.x())*(value/extent)+fixed.x()-next.positionMm.x());
                    else point.setY((point.y()+next.positionMm.y()-fixed.y())*(value/extent)+fixed.y()-next.positionMm.y());
                }
            } else { return PropertyEditResult::InvalidDimension; }
        }
        else { return PropertyEditResult::Unsupported; }
        // 配置をローカル座標へ統合し、移動済み図形でも有効な実寸範囲全体を編集できるようにする。
        if (auto *rect = std::get_if<QRectF>(&next.geometryMm)) *rect = rect->translated(next.positionMm);
        else if (auto *circle = std::get_if<CircleGeometry>(&next.geometryMm)) circle->centerMm += next.positionMm;
        else if (auto *text=std::get_if<TextGeometry>(&next.geometryMm)) text->anchorMm += next.positionMm;
        else std::get<QPolygonF>(next.geometryMm).translate(next.positionMm);
        next.positionMm = {};
        if (!document.updateShape(next)) {
            return PropertyEditResult::InvalidShape;
        }
        return PropertyEditResult::Applied;
    }
    // line: 現在の確定済み形状を実寸の端点へ変換した更新候補。
    QLineF line = std::get<QLineF>(shape.geometryMm).translated(shape.positionMm);
    // first: 座標編集では対象成分だけを更新し、長さ・角度編集では固定する始点（実寸mm）。
    QPointF first = line.p1();
    // second: 更新候補の終点（実寸mm）。未編集成分には丸めた表示値を使わない。
    QPointF second = line.p2();
    if (id == PropertyId::StartX) first.setX(value);
    else if (id == PropertyId::StartY) first.setY(value);
    else if (id == PropertyId::EndX) second.setX(value);
    else if (id == PropertyId::EndY) second.setY(value);
    else if (id == PropertyId::Length) {
        if (value <= 0) { return PropertyEditResult::InvalidLength; }
        // 先に単位方向へ変換し、極端に短い元の線でも倍率の計算をオーバーフローさせない。
        second = first + ((second - first) / line.length()) * value;
    } else if (id == PropertyId::Angle) {
        // degrees: 大きい角度入力でも三角関数の精度を保つ、正規化した角度（度）。
        double degrees = std::fmod(value,360); if (degrees < 0) degrees += 360;
        // direction: 端点更新に使う単位方向。軸方向では微小な計算ずれを残さない。
        QPointF direction;
        if (degrees == 0) direction = {1,0};
        else if (degrees == 90) direction = {0,1};
        else if (degrees == 180) direction = {-1,0};
        else if (degrees == 270) direction = {0,-1};
        else direction = {std::cos(degrees*kPi/180),std::sin(degrees*kPi/180)};
        second = first + direction * line.length();
    } else return PropertyEditResult::Unsupported;
    line.setP1(first); line.setP2(second);
    if (!document.setLineEndpoints(shape.id,line)) {
        return PropertyEditResult::InvalidShape;
    }
    return PropertyEditResult::Applied;
}

/// @copydoc PropertyEditor::editVertex
PropertyEditResult PropertyEditor::editVertex(DrawingDocument &document, ShapeData shape,
                                               VertexEdit action, qsizetype &vertexIndex)
{
    if (shape.kind() != ShapeKind::Polygon) return PropertyEditResult::Unsupported;
    // points: 編集候補の頂点列（実寸mm）。
    auto &points = std::get<QPolygonF>(shape.geometryMm);
    if (vertexIndex < 0 || vertexIndex >= points.size()) return PropertyEditResult::Unsupported;
    // nextIndex: 成功後に表示する頂点位置。
    qsizetype nextIndex = vertexIndex;
    switch (action) {
    case VertexEdit::Insert: {
        // insert: 開いた終点なら手前の辺、その他は直後に挿入する位置。
        const qsizetype insert = !shape.polygonClosed && vertexIndex == points.size() - 1
            ? vertexIndex : vertexIndex + 1;
        // midpoint: 挿入する辺の中点（ローカル実寸mm）。
        const QPointF midpoint = (points[insert - 1] + points[insert % points.size()]) / 2;
        points.insert(insert, midpoint);
        shape.polygonVertexIds.insert(insert, QUuid::createUuid());
        nextIndex = insert;
        break;
    }
    case VertexEdit::Remove:
        if (points.size() <= (shape.polygonClosed ? 3 : 2)) return PropertyEditResult::InvalidDimension;
        points.removeAt(vertexIndex);
        shape.polygonVertexIds.removeAt(vertexIndex);
        nextIndex = std::min(vertexIndex, points.size() - 1);
        break;
    case VertexEdit::Reverse:
        std::reverse(points.begin(), points.end());
        std::reverse(shape.polygonVertexIds.begin(), shape.polygonVertexIds.end());
        nextIndex = points.size() - 1 - vertexIndex;
        break;
    }
    // previous: 確定できなかった場合に復元する頂点の選択位置。
    const qsizetype previous = vertexIndex;
    vertexIndex = nextIndex;
    if (!document.updateShape(shape)) {
        vertexIndex = previous;
        return PropertyEditResult::InvalidShape;
    }
    return PropertyEditResult::Applied;
}

/// @copydoc PropertyEditor::setPolygonClosed
bool PropertyEditor::setPolygonClosed(DrawingDocument &document, ShapeData shape, bool closed)
{
    if (shape.kind() != ShapeKind::Polygon) return false;
    shape.polygonClosed = closed;
    return document.updateShape(shape);
}

/// @copydoc PropertyEditor::setTextAlignment
bool PropertyEditor::setTextAlignment(DrawingDocument &document, ShapeData shape,
                                      TextHorizontalAlignment horizontal, TextVerticalAlignment vertical)
{
    if (shape.kind() != ShapeKind::Text) return false;
    // text: 基準点と設定サイズを維持する元の文字。
    const auto &text = std::get<TextGeometry>(shape.geometryMm);
    // geometry: 新しい揃えで計算した字形。
    const auto geometry = makeTextGeometry(text.text, text.pointSizePt, text.anchorMm, horizontal, vertical);
    if (!geometry) return false;
    shape.geometryMm = *geometry;
    return document.updateShape(shape);
}
