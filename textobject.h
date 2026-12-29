/**
 * @file textobject.h
 * @brief 揃え・設定サイズと字形キャッシュを保持する図形型を宣言する。
 */
#ifndef TEXTOBJECT_H
#define TEXTOBJECT_H

#include "cadobject.h"

/// @brief 揃え・設定サイズと字形キャッシュに基づく図形固有の幾何を扱う。
class TextObject final : public CadObject
{
public:
    /// @brief 図形の値を独立して取得する。
    /// @param data この型の形状を含む変換元。
    explicit TextObject(const ShapeData &data);

    /// @copydoc CadObject::kind
    ShapeKind kind() const override { return ShapeKind::Text; }
    /// @copydoc CadObject::localPath
    QPainterPath localPath(double textModelScale = 1) const override;
    /// @copydoc CadObject::clone
    std::unique_ptr<CadObject> clone() const override;
    /// @copydoc CadObject::snapshot
    ShapeData snapshot() const override;

    /// @copydoc CadObject::boundingRect
    QRectF boundingRect(double textModelScale = 1) const override;

private:
    /// @copydoc CadObject::hasValidGeometry
    bool hasValidGeometry(double textModelScale) const override;

    /// @brief 基準点を固定して1emの字形を実寸mmへ換算する。
    /// @param textModelScale 紙面寸法を実寸mmに換算する倍率。
    QTransform glyphTransform(double textModelScale) const;

    TextGeometry m_geometry; // 配置を加える前の揃え・設定サイズと字形キャッシュ。
};

#endif
