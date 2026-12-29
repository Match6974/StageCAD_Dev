/**
 * @file circleobject.h
 * @brief 中心・半径と円弧角を保持する図形型を宣言する。
 */
#ifndef CIRCLEOBJECT_H
#define CIRCLEOBJECT_H

#include "cadobject.h"

/// @brief 中心・半径と円弧角に基づく図形固有の幾何を扱う。
class CircleObject final : public CadObject
{
public:
    /// @brief 図形の値を独立して取得する。
    /// @param data この型の形状を含む変換元。
    explicit CircleObject(const ShapeData &data);

    /// @copydoc CadObject::kind
    ShapeKind kind() const override { return ShapeKind::Circle; }
    /// @copydoc CadObject::localPath
    QPainterPath localPath(double textModelScale = 1) const override;
    /// @copydoc CadObject::clone
    std::unique_ptr<CadObject> clone() const override;
    /// @copydoc CadObject::snapshot
    ShapeData snapshot() const override;

private:
    /// @copydoc CadObject::hasValidGeometry
    bool hasValidGeometry(double textModelScale) const override;

    CircleGeometry m_geometry; // 配置を加える前の中心・半径と円弧角。
};

#endif
