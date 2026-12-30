/**
 * @file shapedata.cpp
 * @brief 図形の種類別形状、実寸mmの配置、IDと形状検証を定義する。
 */

#include "shapedata.h"
#include "circleobject.h"
#include "dimensionobject.h"
#include "lineobject.h"
#include "polygonobject.h"
#include "rectangleobject.h"
#include "textobject.h"
#include <cmath>
#include <limits>
#include <type_traits>

/// @brief 文字固有の水平3種類・垂直4種類だけを受け付ける。
/// @param horizontal 左・中央・右の水平揃え。
/// @param vertical 上・先頭行ベースライン・中央・下の垂直基準。
bool validTextAlignment(TextHorizontalAlignment horizontal,TextVerticalAlignment vertical) {
    return horizontal >= TextHorizontalAlignment::Left && horizontal <= TextHorizontalAlignment::Right
        && vertical >= TextVerticalAlignment::Top && vertical <= TextVerticalAlignment::Bottom;
}

namespace {

/// @brief 値の形状種別に応じた派生型で処理を呼び出す。互換経路の幾何計算ではヒープを使わない。
/// @param data 変換元の形状データ。
/// @param operation 派生型を型引数として呼び出す処理。
template<class Operation>
auto dispatchObject(const ShapeData &data, Operation operation)
{
    switch (data.kind()) {
    case ShapeKind::Line: return operation(static_cast<LineObject *>(nullptr));
    case ShapeKind::Rectangle: return operation(static_cast<RectangleObject *>(nullptr));
    case ShapeKind::Circle: return operation(static_cast<CircleObject *>(nullptr));
    case ShapeKind::Polygon: return operation(static_cast<PolygonObject *>(nullptr));
    case ShapeKind::Dimension:
        if (std::get<DimensionGeometry>(data.geometryMm).chain)
            return operation(static_cast<ChainDimensionObject *>(nullptr));
        return operation(static_cast<LinearDimensionObject *>(nullptr));
    case ShapeKind::Text: return operation(static_cast<TextObject *>(nullptr));
    }
    Q_UNREACHABLE();
}

} // namespace

/// @copydoc makeCadObject
std::unique_ptr<CadObject> makeCadObject(const ShapeData &data)
{
    return dispatchObject(data, [&data](auto *type) -> std::unique_ptr<CadObject> {
        // ObjectType: 値の種類に対応する所有図形の型。
        using ObjectType = std::remove_pointer_t<decltype(type)>;
        return std::make_unique<ObjectType>(data);
    });
}

/// @brief 形状データの型から図形の種類を返す。
ShapeKind ShapeData::kind() const
{
    if (std::holds_alternative<QLineF>(geometryMm)) return ShapeKind::Line;
    if (std::holds_alternative<QRectF>(geometryMm)) return ShapeKind::Rectangle;
    if (std::holds_alternative<CircleGeometry>(geometryMm)) return ShapeKind::Circle;
    if (std::holds_alternative<TextGeometry>(geometryMm)) return ShapeKind::Text;
    if (std::holds_alternative<DimensionGeometry>(geometryMm)) return ShapeKind::Dimension;
    return ShapeKind::Polygon;
}

/// @brief 四角形のローカル左下を動かさず、CAD座標で反時計回りに回転する。
QTransform ShapeData::rectangleTransform() const
{
    if (kind() == ShapeKind::Rectangle) {
        return RectangleObject(*this).rotation();
    }
    return {};
}
/// @brief サイズ・角度変更時に保持する基準点の実寸座標を返す。
/// @param fraction 基準点の相対位置。CADの下側がY=0。
QPointF ShapeData::referencePoint(QPointF fraction) const
{
    if (const auto *rect = std::get_if<QRectF>(&geometryMm))
        return rectangleTransform().map(rect->topLeft()+QPointF(rect->width()*fraction.x(),rect->height()*fraction.y()))+positionMm;
    if (const auto *text = std::get_if<TextGeometry>(&geometryMm)) return text->anchorMm + positionMm;
    // bounds: 多角形の配置済み外接範囲（実寸mm）。
    const QRectF bounds = boundsMm();
    return bounds.topLeft()+QPointF(bounds.width()*fraction.x(),bounds.height()*fraction.y());
}
/// @brief 円弧・開いた多角形では、内部や閉じていない辺を選択対象にしない。
bool ShapeData::isFilled() const
{
    if (kind() == ShapeKind::Line) return false;
    if (const auto *circle = std::get_if<CircleGeometry>(&geometryMm)) return circle->sweepAngleDeg == 360;
    return kind() != ShapeKind::Polygon || polygonClosed;
}

/// @brief 配置移動量を加える前の形状を、描画・選択判定用のパスへ変換する。
QPainterPath ShapeData::localPath(double textModelScale) const
{
    return dispatchObject(*this, [this, textModelScale](auto *type) {
        // ObjectType: この値の幾何計算を担当する派生型。
        using ObjectType = std::remove_pointer_t<decltype(type)>;
        return ObjectType(*this).localPath(textModelScale);
    });
}

/// @brief 配置移動量を含めた実寸mmの外接矩形を返す。
QRectF ShapeData::boundsMm(double textModelScale) const {
    if (kind() == ShapeKind::Text) {
        return TextObject(*this).boundingRect(textModelScale);
    }
    return localPath(textModelScale).boundingRect().translated(positionMm);
}

/// @brief 座標の各成分が有限で、実寸mmの許容範囲内にあるかを返す。
/// @param point 用紙中心基準の実寸座標（mm）。
bool ShapeData::validPoint(QPointF point)
{
    return std::isfinite(point.x()) && std::isfinite(point.y())
        && std::abs(point.x()) <= CoordinateLimitMm && std::abs(point.y()) <= CoordinateLimitMm;
}

/// @brief 全頂点が有効で、同一直線上にない3点以上を含むかを確認する。
/// @param points 指定順に並ぶ多角形の頂点列（実寸mm）。
bool ShapeData::validPolygon(const QPolygonF &points)
{
    if (points.size() < 3) return false;
    // point: 用紙中心基準の実寸座標（mm）。
    for (QPointF point : points) if (!validPoint(point)) return false;
    // first: 用紙中心基準の実寸座標（mm）。
    const QPointF first = points[0];
    // i: 頂点やボタンを走査するインデックス。
    for (qsizetype i = 1; i + 1 < points.size(); ++i) {
        // a: 最初の頂点から比較する頂点へ向かう第1のベクトル（実寸mm）。
        // b: 最初の頂点から次の頂点へ向かう第2のベクトル（実寸mm）。
        const QPointF a = points[i] - first, b = points[i + 1] - first;
        // lhs: 外積の第1項。桁落ちを抑えるためlong doubleで計算する。
        const long double lhs = static_cast<long double>(a.x()) * b.y();
        // rhs: 外積の第2項。第1項と比較して非共線性を調べる。
        const long double rhs = static_cast<long double>(a.y()) * b.x();
        // tolerance: 外積の丸め誤差を吸収する相対的な許容差。
        const long double tolerance = 64 * std::numeric_limits<double>::epsilon()
            * (std::abs(lhs) + std::abs(rhs));
        if (std::abs(lhs - rhs) > tolerance) return true;
    }
    return false;
}

/// @brief ID・形状・配置が有効かを確認する。大きさ0や範囲外の形状は拒否する。
bool ShapeData::isValid(double textModelScale) const
{
    if (kind() != ShapeKind::Rectangle && rectangleAngleDeg != 0) {
        return false;
    }
    return dispatchObject(*this, [this, textModelScale](auto *type) {
        // ObjectType: この値を検証する派生型。
        using ObjectType = std::remove_pointer_t<decltype(type)>;
        return ObjectType(*this).isValid(textModelScale);
    });
}
