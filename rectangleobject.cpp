/**
 * @file rectangleobject.cpp
 * @brief 回転前の矩形に基づく形状、検証、状態複製を実装する。
 */
#include "rectangleobject.h"

#include <cmath>

/// @copydoc RectangleObject::RectangleObject
RectangleObject::RectangleObject(const ShapeData &data)
    : CadObject(data), m_geometry(std::get<QRectF>(data.geometryMm)), m_angleDeg(data.rectangleAngleDeg)
{
}

/// @copydoc CadObject::localPath
QPainterPath RectangleObject::localPath(double ) const
{
    // path: 回転前の矩形パス（実寸mm）。
    QPainterPath path;
    path.addRect(m_geometry);
    return rotation().map(path);
}

/// @copydoc CadObject::hasValidGeometry
bool RectangleObject::hasValidGeometry(double ) const
{
    return std::isfinite(m_angleDeg) && ShapeData::validPoint(m_geometry.topLeft()) && ShapeData::validPoint(m_geometry.bottomRight())
        && m_geometry.width() > 0 && m_geometry.height() > 0;
}

/// @copydoc CadObject::clone
std::unique_ptr<CadObject> RectangleObject::clone() const
{
    return std::make_unique<RectangleObject>(*this);
}

/// @copydoc CadObject::snapshot
ShapeData RectangleObject::snapshot() const
{
    // data: 固有属性を含む独立した履歴・UI用の値。
    ShapeData data = makeSnapshot(m_geometry);
    data.rectangleAngleDeg = m_angleDeg;
    return data;
}

/// @copydoc RectangleObject::rotation
QTransform RectangleObject::rotation() const
{
    // transform: 回転前のローカル左下（実寸mm）を固定する変換。
    QTransform transform;
    transform.translate(m_geometry.x(), m_geometry.y());
    transform.rotate(m_angleDeg);
    transform.translate(-m_geometry.x(), -m_geometry.y());
    return transform;
}
