/**
 * @file dimensionassociation.h
 * @brief 寸法作成用の測定点取得と既存参照の解決を定義する。
 */
#ifndef DIMENSIONASSOCIATION_H
#define DIMENSIONASSOCIATION_H

#include "shapedata.h"

class DrawingDocument;

/// @brief スナップが取得した位置とその図形内の意味。
struct DimensionSnap
{
    QPointF positionMm; // CAD実寸座標。
    DimensionReference reference; // 同一レイヤーで連動する場合に採用する参照情報。
};

/// @brief 保存された参照から現在の測定点を求める。参照先が消失すれば空を返す。
/// @param shape 参照される図形の現在または確定候補の値。
/// @param reference 図形UUIDと点・辺などの識別。
std::optional<QPointF> resolveDimensionReference(const ShapeData &shape, const DimensionReference &reference);

/// @brief 画面上で最も近い8px以内の寸法用測定点を探す。
/// @param document 図形と描画順の参照元。
/// @param cursorMm カーソルのCAD実寸座標。
/// @param worldToViewport 実寸mmから画面pxへの変換。
std::optional<DimensionSnap> snapDimensionPoint(const DrawingDocument &document, QPointF cursorMm,
                                                const QTransform &worldToViewport);

#endif
