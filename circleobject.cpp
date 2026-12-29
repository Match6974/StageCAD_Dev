/**
 * @file circleobject.cpp
 * @brief 中心・半径と円弧角に基づく形状、検証、状態複製を実装する。
 */
#include "circleobject.h"

#include <cmath>

/// @copydoc CircleObject::CircleObject
CircleObject::CircleObject(const ShapeData &data)
    : CadObject(data), m_geometry(std::get<CircleGeometry>(data.geometryMm))
{
}

/// @copydoc CadObject::localPath
QPainterPath CircleObject::localPath(double ) const
{
    // path: CAD座標上の真円または開いた円弧（実寸mm）。
    QPainterPath path;
    if (m_geometry.sweepAngleDeg == 360) {
        path.addEllipse(m_geometry.centerMm, m_geometry.radiusMm, m_geometry.radiusMm);
    } else {
        // radius: 外接矩形を組み立てる半径ベクトル（実寸mm）。
        const QPointF radius(m_geometry.radiusMm, m_geometry.radiusMm);
        // extent: 円弧の元になる真円の外接矩形（実寸mm）。
        const QRectF extent(m_geometry.centerMm - radius, QSizeF(2 * m_geometry.radiusMm, 2 * m_geometry.radiusMm));
        path.arcMoveTo(extent, -m_geometry.startAngleDeg);
        path.arcTo(extent, -m_geometry.startAngleDeg, -m_geometry.sweepAngleDeg);
    }
    return path;
}

/// @copydoc CadObject::hasValidGeometry
bool CircleObject::hasValidGeometry(double ) const
{
    if (!std::isfinite(m_geometry.startAngleDeg) || !std::isfinite(m_geometry.sweepAngleDeg)
        || m_geometry.sweepAngleDeg <= 0 || m_geometry.sweepAngleDeg > 360
        || !ShapeData::validPoint(m_geometry.centerMm) || !std::isfinite(m_geometry.radiusMm)
        || m_geometry.radiusMm <= 0) {
        return false;
    }
    // radius: 真円の外接範囲を検証する半径ベクトル（実寸mm）。
    const QPointF radius(m_geometry.radiusMm, m_geometry.radiusMm);
    return ShapeData::validPoint(m_geometry.centerMm - radius) && ShapeData::validPoint(m_geometry.centerMm + radius);
}

/// @copydoc CadObject::clone
std::unique_ptr<CadObject> CircleObject::clone() const
{
    return std::make_unique<CircleObject>(*this);
}

/// @copydoc CadObject::snapshot
ShapeData CircleObject::snapshot() const
{
    return makeSnapshot(m_geometry);
}
