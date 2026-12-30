/**
 * @file polygonobject.h
 * @brief 順序付き頂点列を保持する図形型を宣言する。
 */
#ifndef POLYGONOBJECT_H
#define POLYGONOBJECT_H

#include "cadobject.h"

/// @brief 順序付き頂点列に基づく図形固有の幾何を扱う。
class PolygonObject final : public CadObject
{
public:
    /// @brief 図形の値を独立して取得する。
    /// @param data この型の形状を含む変換元。
    explicit PolygonObject(const ShapeData &data);

    /// @copydoc CadObject::kind
    ShapeKind kind() const override { return ShapeKind::Polygon; }
    /// @copydoc CadObject::localPath
    QPainterPath localPath(double textModelScale = 1) const override;
    /// @copydoc CadObject::clone
    std::unique_ptr<CadObject> clone() const override;
    /// @copydoc CadObject::snapshot
    ShapeData snapshot() const override;

private:
    /// @copydoc CadObject::hasValidGeometry
    bool hasValidGeometry(double textModelScale) const override;

    QList<QUuid> m_vertexIds; // 測定点参照に用いる頂点の安定ID。
    QPolygonF m_geometry; // 配置を加える前の順序付き頂点列。
    bool m_closed; // 終点と始点を結ぶ場合はtrue。
};

#endif
