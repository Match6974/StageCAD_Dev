/**
 * @file dimensionobject.h
 * @brief 縦横寸法を文書が所有できる図形として定義する。
 */
#ifndef DIMENSIONOBJECT_H
#define DIMENSIONOBJECT_H

#include "cadobject.h"

/// @brief 縦横寸法の幾何、描画、複製を扱う。
class DimensionObject final : public CadObject
{
public:
    /// @brief 寸法候補を独立した状態として取り込む。
    /// @param data 寸法形状と配置を含む候補。
    explicit DimensionObject(const ShapeData &data);

    /// @copydoc CadObject::kind
    ShapeKind kind() const override { return ShapeKind::Dimension; }
    /// @copydoc CadObject::localPath
    QPainterPath localPath(double scale = 1) const override;
    /// @copydoc CadObject::clone
    std::unique_ptr<CadObject> clone() const override;
    /// @copydoc CadObject::snapshot
    ShapeData snapshot() const override;

private:
    /// @copydoc CadObject::hasValidGeometry
    bool hasValidGeometry(double scale) const override;

    DimensionGeometry m_geometry; // 測定点、配置、表示設定。
};

#endif
