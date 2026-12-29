/**
 * @file cadobject.h
 * @brief 文書が所有する図形の識別子・配置・幾何契約を宣言する。
 */
#ifndef CADOBJECT_H
#define CADOBJECT_H

#include "shapedata.h"

#include <memory>

/// @brief 確定図形の共通契約。外部参照とレイヤーの編集可否は文書が検証する。
class CadObject
{
public:
    /// @brief 派生型の形状と属性を解放する。
    virtual ~CadObject() = default;

    /// @brief 文書内で維持する図形UUIDを返す。
    QUuid id() const { return m_id; }
    /// @brief 所属レイヤーのUUIDを返す。
    QUuid layerId() const { return m_layerId; }
    /// @brief ローカル形状に加える配置移動量（実寸mm）を返す。
    QPointF position() const { return m_position; }
    /// @brief 編集候補の配置を移動する。
    /// @param deltaMm 現在の位置に加える実寸mmの移動量。
    void translate(QPointF deltaMm);

    /// @brief 図形の種類を返す。
    virtual ShapeKind kind() const = 0;
    /// @brief 配置前のローカル形状を返す。
    /// @param textModelScale 文字の紙面寸法を実寸mmに換算する倍率。
    virtual QPainterPath localPath(double textModelScale = 1) const = 0;
    /// @brief 配置込みの幾何境界（実寸mm）を返す。ペン幅は含めない。
    /// @param textModelScale 文字の紙面寸法を実寸mmに換算する倍率。
    virtual QRectF boundingRect(double textModelScale = 1) const;
    /// @brief 識別子・配置・形状と配置後の範囲を検証する。
    /// @param textModelScale 文字の紙面寸法を実寸mmに換算する倍率。
    bool isValid(double textModelScale = 1) const;
    /// @brief 同じUUIDを持つ独立した編集候補を返す。
    virtual std::unique_ptr<CadObject> clone() const = 0;
    /// @brief 既存UI・履歴との接続用に独立した値を返す。
    virtual ShapeData snapshot() const = 0;

protected:
    /// @brief 文書または履歴が与えた識別子と配置を取り込む。
    /// @param data 変換元の値。参照は保持しない。
    explicit CadObject(const ShapeData &data);
    /// @brief 共通属性と型固有の形状を一つの値にまとめる。
    /// @param geometryMm 配置前の形状（実寸mm）。
    ShapeData makeSnapshot(ShapeGeometry geometryMm) const;
    /// @brief 派生型が保持するローカル幾何の妥当性を検証する。
    /// @param textModelScale 文字の紙面寸法を実寸mmに換算する倍率。
    virtual bool hasValidGeometry(double textModelScale) const = 0;

private:
    QUuid m_id; // 図形の永続的な識別子。
    QUuid m_layerId; // 所属レイヤーの識別子。
    QPointF m_position; // ローカル形状に加える配置移動量（実寸mm）。
};

#endif
