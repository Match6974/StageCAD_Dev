/**
 * @file dimensionobject.h
 * @brief 縦横寸法を文書が所有できる図形として定義する。
 */
#ifndef DIMENSIONOBJECT_H
#define DIMENSIONOBJECT_H

#include "cadobject.h"

/// @brief 縦横寸法の幾何、描画、複製を扱う。
class DimensionObject : public CadObject
{
public:
    /// @copydoc CadObject::kind
    ShapeKind kind() const override { return ShapeKind::Dimension; }
    /// @copydoc CadObject::localPath
    QPainterPath localPath(double scale = 1) const override;
    /// @copydoc CadObject::snapshot
    ShapeData snapshot() const override;

protected:
    /// @brief 標準・直列で共通の測定点と表示設定を取り込む。
    /// @param data 寸法形状と配置を含む候補。
    explicit DimensionObject(const ShapeData &data);

private:
    /// @copydoc CadObject::hasValidGeometry
    bool hasValidGeometry(double scale) const override;

    DimensionGeometry m_geometry; // 測定点、配置、表示設定。
};

/// @brief 二つの測定点で構成される標準の縦横寸法。
class LinearDimensionObject final : public DimensionObject
{
public:
    /// @copydoc DimensionObject::DimensionObject
    explicit LinearDimensionObject(const ShapeData &data);
    /// @copydoc CadObject::clone
    std::unique_ptr<CadObject> clone() const override;
};

/// @brief 一区間以上の測定点を共有する直列寸法。
class ChainDimensionObject final : public DimensionObject
{
public:
    /// @copydoc DimensionObject::DimensionObject
    explicit ChainDimensionObject(const ShapeData &data);
    /// @copydoc CadObject::clone
    std::unique_ptr<CadObject> clone() const override;
};

#endif
