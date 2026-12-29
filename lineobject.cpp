/**
 * @file lineobject.cpp
 * @brief 端点に基づく形状、検証、状態複製を実装する。
 */
#include "lineobject.h"

/// @copydoc LineObject::LineObject
LineObject::LineObject(const ShapeData &data)
    : CadObject(data), m_geometry(std::get<QLineF>(data.geometryMm))
{
}

/// @copydoc CadObject::localPath
QPainterPath LineObject::localPath(double ) const
{
    // path: 端点を結ぶ開いたパス（実寸mm）。
    QPainterPath path;
    path.moveTo(m_geometry.p1());
    path.lineTo(m_geometry.p2());
    return path;
}

/// @copydoc CadObject::hasValidGeometry
bool LineObject::hasValidGeometry(double ) const
{
    return ShapeData::validPoint(m_geometry.p1()) && ShapeData::validPoint(m_geometry.p2()) && m_geometry.length() > 0;
}

/// @copydoc CadObject::clone
std::unique_ptr<CadObject> LineObject::clone() const
{
    return std::make_unique<LineObject>(*this);
}

/// @copydoc CadObject::snapshot
ShapeData LineObject::snapshot() const
{
    return makeSnapshot(m_geometry);
}
