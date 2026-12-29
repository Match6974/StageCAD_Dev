/**
 * @file lineobject.h
 * @brief 端点を保持する図形型を宣言する。
 */
#ifndef LINEOBJECT_H
#define LINEOBJECT_H

#include "cadobject.h"

/// @brief 端点に基づく図形固有の幾何を扱う。
class LineObject final : public CadObject
{
public:
    /// @brief 図形の値を独立して取得する。
    /// @param data この型の形状を含む変換元。
    explicit LineObject(const ShapeData &data);

    /// @copydoc CadObject::kind
    ShapeKind kind() const override { return ShapeKind::Line; }
    /// @copydoc CadObject::localPath
    QPainterPath localPath(double textModelScale = 1) const override;
    /// @copydoc CadObject::clone
    std::unique_ptr<CadObject> clone() const override;
    /// @copydoc CadObject::snapshot
    ShapeData snapshot() const override;

private:
    /// @copydoc CadObject::hasValidGeometry
    bool hasValidGeometry(double textModelScale) const override;

    QLineF m_geometry; // 配置を加える前の端点。
};

#endif
