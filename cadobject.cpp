/**
 * @file cadobject.cpp
 * @brief 図形に共通する配置と妥当性検証を実装する。
 */
#include "cadobject.h"

#include <cmath>
#include <utility>

/// @copydoc CadObject::CadObject
CadObject::CadObject(const ShapeData &data)
    : m_id(data.id), m_layerId(data.layerId), m_position(data.positionMm)
{
}

/// @copydoc CadObject::translate
void CadObject::translate(QPointF deltaMm)
{
    m_position += deltaMm;
}

/// @copydoc CadObject::boundingRect
QRectF CadObject::boundingRect(double textModelScale) const
{
    return localPath(textModelScale).boundingRect().translated(position());
}

/// @copydoc CadObject::isValid
bool CadObject::isValid(double textModelScale) const
{
    if (id().isNull() || !std::isfinite(position().x()) || !std::isfinite(position().y())
        || !hasValidGeometry(textModelScale)) {
        return false;
    }
    // bounds: 配置後の幾何境界（実寸mm）。
    const QRectF bounds = boundingRect(textModelScale);
    return ShapeData::validPoint(bounds.topLeft()) && ShapeData::validPoint(bounds.bottomRight());
}

/// @copydoc CadObject::makeSnapshot
ShapeData CadObject::makeSnapshot(ShapeGeometry geometryMm) const
{
    // data: 呼び出し側が独立して変更できる互換用の値。
    ShapeData data{id(), std::move(geometryMm), position()};
    data.layerId = layerId();
    return data;
}
