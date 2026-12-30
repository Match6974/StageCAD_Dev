/**
 * @file dimensionassociation.cpp
 * @brief 図形ごとの候補点と安定参照を解決する。
 */
#include "dimensionassociation.h"
#include "cadobject.h"
#include "drawingdocument.h"

namespace {

/// @brief 一つの図形から解決可能な測定点の識別子を求める。
/// @param shape ポリゴンでは安定した頂点IDを持つ確定図形。
QList<DimensionReference> references(const ShapeData &shape)
{
    // result: 一つの図形内で比較する順序を固定した測定点一覧。
    QList<DimensionReference> result;
    // addRoles: 図形内で意味が固定の参照を追加する処理。
    const auto addRoles = [&](DimensionTargetKind kind, int count) {
        for (int role = 0; role < count; ++role) result.append({shape.id, kind, role, {}, {}});
    };
    switch (shape.kind()) {
    case ShapeKind::Line: addRoles(DimensionTargetKind::Line, 3); break;
    case ShapeKind::Rectangle: addRoles(DimensionTargetKind::Rectangle, 9); break;
    case ShapeKind::Circle:
        if (std::get<CircleGeometry>(shape.geometryMm).sweepAngleDeg == 360)
            addRoles(DimensionTargetKind::Circle, 5);
        break;
    case ShapeKind::Polygon:
        // index: 存続する頂点と隣接辺を安定したIDで指定する位置。
        for (qsizetype index = 0; index < shape.polygonVertexIds.size(); ++index) {
            // vertex: 頂点のUUID。並べ替えによって変化しない。
            const auto vertex = shape.polygonVertexIds.at(index);
            result.append({shape.id, DimensionTargetKind::PolygonVertex, 0, vertex, {}});
            if (index + 1 < shape.polygonVertexIds.size() || shape.polygonClosed) {
                result.append({shape.id, DimensionTargetKind::PolygonEdge, 0, vertex,
                    shape.polygonVertexIds.at((index + 1) % shape.polygonVertexIds.size())});
            }
        }
        break;
    case ShapeKind::Text:
    case ShapeKind::Dimension:
        break;
    }
    return result;
}
}

/// @copydoc resolveDimensionReference
std::optional<QPointF> resolveDimensionReference(const ShapeData &shape, const DimensionReference &reference)
{
    if (shape.id != reference.shapeId) return std::nullopt;
    // role: 固定した図形内の測定点の意味。
    const int role = reference.role;
    switch (reference.kind) {
    case DimensionTargetKind::Line: {
        // line: 実寸mmの両端点を読み取る線分。
        const auto *line = std::get_if<QLineF>(&shape.geometryMm);
        if (!line || role < 0 || role >= 3) return std::nullopt;
        return (role == 0 ? line->p1() : role == 1 ? line->p2() : line->center()) + shape.positionMm;
    }
    case DimensionTargetKind::Rectangle:
        if (shape.kind() != ShapeKind::Rectangle || role < 0 || role >= 9) return std::nullopt;
        return shape.referencePoint({(role % 3) * 0.5, (role / 3) * 0.5});
    case DimensionTargetKind::Circle: {
        // circle: 連動候補が定義されている真円の中心と半径。
        const auto *circle = std::get_if<CircleGeometry>(&shape.geometryMm);
        if (!circle || circle->sweepAngleDeg != 360 || role < 0 || role >= 5) return std::nullopt;
        // directions: 中心とCAD軸上の四方を選ぶ単位ベクトル。
        const QPointF directions[] = {{0,0}, {1,0}, {0,1}, {-1,0}, {0,-1}};
        return circle->centerMm + shape.positionMm + directions[role] * circle->radiusMm;
    }
    case DimensionTargetKind::PolygonVertex:
    case DimensionTargetKind::PolygonEdge: {
        // points: 元の識別子と対応した多角形の頂点列。
        const auto *points = std::get_if<QPolygonF>(&shape.geometryMm);
        if (!points || points->size() != shape.polygonVertexIds.size()) return std::nullopt;
        // first: 一端の現在の頂点位置。
        const auto first = shape.polygonVertexIds.indexOf(reference.firstVertex);
        if (first < 0) return std::nullopt;
        if (reference.kind == DimensionTargetKind::PolygonVertex) return points->at(first) + shape.positionMm;
        // last: 他端の現在の頂点位置。順序反転で同じ辺が存続することを許容する。
        const auto last = shape.polygonVertexIds.indexOf(reference.lastVertex);
        if (last < 0 || first == last) return std::nullopt;
        const auto difference = std::abs(last - first); // 頂点順の位置差。
        if (difference != 1 && (!shape.polygonClosed || difference != points->size() - 1)) return std::nullopt;
        return (points->at(first) + points->at(last)) / 2 + shape.positionMm;
    }
    }
    return std::nullopt;
}

/// @copydoc snapDimensionPoint
std::optional<DimensionSnap> snapDimensionPoint(const DrawingDocument &document, QPointF cursorMm,
                                                const QTransform &worldToViewport)
{
    // cursorPx: 実寸から換算したカーソル位置（px）。
    const QPointF cursorPx = worldToViewport.map(cursorMm);
    // bestDistanceSquared: 初期の8px上限と、見つかった候補の距離の二乗。
    double bestDistanceSquared = 64;
    // best: 同距離の場合に最前面を保持する現在の候補。
    std::optional<DimensionSnap> best;
    bool bestCanLink = false; // 同一点に重なる候補では同一レイヤーを優先する。
    // it: 文書の描画順を手前から奥へ走査する位置。
    for (auto it = document.drawOrder().rbegin(); it != document.drawOrder().rend(); ++it) {
        // object: 候補図形の正本。非表示・グレイの図形と寸法等を対象から外す。
        const auto *object = document.findObject(*it);
        if (!object || object->kind() == ShapeKind::Dimension || object->kind() == ShapeKind::Text
            || document.effectiveLayerVisibility(object->layerId()) != LayerVisibility::Visible) continue;
        // data: 参照候補を解決する間だけ使用する図形の値。
        const auto data = object->snapshot();
        // reference: 形状内で固有の意味を持つ候補。
        for (const auto &reference : references(data)) {
            // point: 現在の配置と形状を反映した測定点（実寸mm）。
            const auto point = resolveDimensionReference(data, reference);
            if (!point) continue;
            // delta: カーソルと候補の差（px）。
            const QPointF delta = worldToViewport.map(*point) - cursorPx;
            // distance: 比較に使用する距離の二乗（px²）。
            const double distance = QPointF::dotProduct(delta, delta);
            const bool canLink = document.dimensionLinking() && object->layerId() == document.activeLayerId();
            const bool preferredTie = distance == bestDistanceSquared
                && (!best || (*point == best->positionMm && canLink && !bestCanLink));
            if (distance < bestDistanceSquared || preferredTie) {
                bestDistanceSquared = distance;
                best = DimensionSnap{*point, reference};
                bestCanLink = canLink;
            }
        }
    }
    return best;
}
