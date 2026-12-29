/**
 * @file rectangleobject.h
 * @brief 回転前の矩形を保持する図形型を宣言する。
 */
#ifndef RECTANGLEOBJECT_H
#define RECTANGLEOBJECT_H

#include "cadobject.h"

/// @brief 回転前の矩形に基づく図形固有の幾何を扱う。
class RectangleObject final : public CadObject
{
public:
    /// @brief 図形の値を独立して取得する。
    /// @param data この型の形状を含む変換元。
    explicit RectangleObject(const ShapeData &data);

    /// @copydoc CadObject::kind
    ShapeKind kind() const override { return ShapeKind::Rectangle; }
    /// @copydoc CadObject::localPath
    QPainterPath localPath(double textModelScale = 1) const override;
    /// @copydoc CadObject::clone
    std::unique_ptr<CadObject> clone() const override;
    /// @copydoc CadObject::snapshot
    ShapeData snapshot() const override;

    /// @brief ローカル左下を固定する回転変換を返す。
    QTransform rotation() const;

private:
    /// @copydoc CadObject::hasValidGeometry
    bool hasValidGeometry(double textModelScale) const override;

    QRectF m_geometry; // 配置を加える前の回転前の矩形。
    double m_angleDeg; // ローカル左下回りの反時計回りの角度（度）。
};

#endif
