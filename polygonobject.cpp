/**
 * @file polygonobject.cpp
 * @brief 順序付き頂点列に基づく形状、検証、状態複製を実装する。
 */
#include "polygonobject.h"

/// @copydoc PolygonObject::PolygonObject
PolygonObject::PolygonObject(const ShapeData &data)
    : CadObject(data), m_vertexIds(data.polygonVertexIds), m_geometry(std::get<QPolygonF>(data.geometryMm)), m_closed(data.polygonClosed)
{
}

/// @copydoc CadObject::localPath
QPainterPath PolygonObject::localPath(double ) const
{
    // path: 頂点順を保ったパス（実寸mm）。
    QPainterPath path;
    path.addPolygon(m_geometry);
    if (m_closed) {
        path.closeSubpath();
    }
    return path;
}

/// @copydoc CadObject::hasValidGeometry
bool PolygonObject::hasValidGeometry(double ) const
{
    if (m_closed) {
        return ShapeData::validPolygon(m_geometry);
    }
    if (m_geometry.size() < 2) {
        return false;
    }
    // point: 開いた形状の各頂点（実寸mm）。
    for (const QPointF point : m_geometry) {
        if (!ShapeData::validPoint(point)) {
            return false;
        }
    }
    // bounds: すべての頂点が同一点にあるかを判定する範囲（実寸mm）。
    const QRectF bounds = m_geometry.boundingRect();
    return bounds.width() != 0 || bounds.height() != 0;
}

/// @copydoc CadObject::clone
std::unique_ptr<CadObject> PolygonObject::clone() const
{
    return std::make_unique<PolygonObject>(*this);
}

/// @copydoc CadObject::snapshot
ShapeData PolygonObject::snapshot() const
{
    // data: 固有属性を含む独立した履歴・UI用の値。
    ShapeData data = makeSnapshot(m_geometry);
    data.polygonClosed = m_closed;
    data.polygonVertexIds = m_vertexIds;
    return data;
}
