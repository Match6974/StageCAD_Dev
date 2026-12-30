/**
 * @file scenesynchronizer.h
 * @brief 文書とシーンの表示アイテムの対応、表示範囲、当たり判定を管理する。
 */
#ifndef SCENESYNCHRONIZER_H
#define SCENESYNCHRONIZER_H

#include "drawinglayer.h"

#include <QHash>
#include <QRectF>
#include <QSet>
#include <QTransform>

class DrawingDocument;
struct ShapeData;
class QGraphicsItem;
class QGraphicsScene;

/// @brief 文書の確定図形をQtのシーンへ投影する。アイテムの寿命はシーンが管理する。
class SceneSynchronizer
{
public:
    /// @brief 空の表示対応表を構成する。
    /// @param document この同期器より長く生存する文書。
    /// @param scene この同期器より長く生存するシーン。
    SceneSynchronizer(const DrawingDocument &document, QGraphicsScene &scene);

    /// @brief 一括変更の対象を同期し、追加・削除時だけ描画順を調整する。
    /// @param upserted 追加または変更された図形UUID。
    /// @param removed 削除された図形UUID。
    void apply(const QList<QUuid> &upserted, const QList<QUuid> &removed);
    /// @brief レイヤー状態または文字縮尺が変わった図形だけを更新する。
    void updateLayers();
    /// @brief 確定データを変更せずに移動候補を表示する。
    bool preview(const ShapeData &data);
    /// @brief 表示アイテムを奥から手前の順に参照する。
    const QList<QGraphicsItem *> &items() const { return m_items; }
    /// @brief 管理対象のアイテムの図形UUIDを取得する。
    /// @param item シーンのアイテム。対象外の場合は空のUUIDを返す。
    QUuid shapeId(const QGraphicsItem *item) const;
    /// @brief 更新済みの実寸境界を用紙・PDFの範囲と合成する。
    /// @param base 用紙とPDFを含む実寸範囲（mm）。
    QRectF combinedBounds(QRectF base) const;
    /// @brief 画面上でヒットする最前面の編集可能なアイテムを検索する。
    /// @param pixel 画面上の点（px）。
    /// @param viewportTransform 実寸mmから画面pxへの変換。
    QGraphicsItem *shapeAt(QPoint pixel, const QTransform &viewportTransform) const;

private:
    /// @brief シーン側の参照と前回同期した表示状態。
    struct Entry
    {
        QGraphicsItem *item = nullptr; // シーンが所有する表示アイテム。
        QRectF boundsMm; // 文字では空白・改行を含む確定時の実寸境界。
        LayerVisibility visibility = LayerVisibility::Hidden; // 前回のレイヤー実効表示状態。
        double textScale = 0; // 文字を実寸に換算する縮尺分母。文字以外は0。
    };

    /// @brief 対象を文書から更新し、新規アイテムを生成したときにtrueを返す。
    /// @param id 対象図形UUID。
    bool sync(const QUuid &id);
    /// @brief 文書のUUID順から表示順と重ね順を再構成する。
    void updateOrder();

    const DrawingDocument &m_document; // 図形と所属の正本。
    QGraphicsScene &m_scene; // 描画アイテムの所有先。
    QHash<QUuid, Entry> m_entries; // UUIDと表示アイテム・表示属性の対応。
    QSet<QUuid> m_textIds; // 字形外の空白も候補とする文字UUID。
    QList<QGraphicsItem *> m_items; // 描画順の非所有アイテム参照。
};

#endif
