/**
 * @file dimensiongeometry.cpp
 * @brief 寸法線の実寸幾何と表示用の数値変換を実装する。
 */
#include "dimensiongeometry.h"

#include <algorithm>
#include <cmath>

namespace {
// kAxisToleranceMm: 同軸と新規区間の判定に限って用いる暫定許容誤差。
constexpr double kAxisToleranceMm = 0.000001;
// kDirectionThresholdPx: 方向変更に必要な画面上の距離成分差。
constexpr double kDirectionThresholdPx = 5;

/// @brief 測定方向の座標成分を返す。
/// @param axis 寸法方向。
/// @param point 測定点（実寸mm）。
double along(DimensionAxis axis, QPointF point)
{
    return axis == DimensionAxis::Horizontal ? point.x() : point.y();
}

/// @brief 寸法線に直角な座標成分を返す。
/// @param axis 寸法方向。
/// @param point 測定点（実寸mm）。
double across(DimensionAxis axis, QPointF point)
{
    return axis == DimensionAxis::Horizontal ? point.y() : point.x();
}
}

/// @copydoc dimensionDirection
std::optional<DimensionAxis> dimensionDirection(QPointF firstMm, QPointF lastMm,
                                                QPointF cursorFromMidpointPx,
                                                std::optional<DimensionAxis> previous)
{
    // sameX/sameY: 判定のみに許容誤差を使い、元座標は維持する。
    const bool sameX = std::abs(firstMm.x() - lastMm.x()) <= kAxisToleranceMm;
    const bool sameY = std::abs(firstMm.y() - lastMm.y()) <= kAxisToleranceMm;
    if (sameX && sameY) return std::nullopt;
    if (sameY) return DimensionAxis::Horizontal;
    if (sameX) return DimensionAxis::Vertical;
    // difference: 中点からの縦距離と横距離の差（px）。
    const double difference = std::abs(cursorFromMidpointPx.y()) - std::abs(cursorFromMidpointPx.x());
    if (previous && std::abs(difference) < kDirectionThresholdPx) return previous;
    return difference >= 0 ? DimensionAxis::Horizontal : DimensionAxis::Vertical;
}

/// @copydoc dimensionDistance
double dimensionDistance(DimensionAxis axis, QPointF firstMm, QPointF lastMm)
{
    return std::abs(along(axis, lastMm) - along(axis, firstMm));
}

/// @copydoc canCreateDimension
bool canCreateDimension(DimensionAxis axis, const std::vector<QPointF> &pointsMm)
{
    if (pointsMm.size() < 2) return false;
    // increasing: 最初の区間が確立した測定軸上の増減方向。
    const bool increasing = along(axis, pointsMm[1]) > along(axis, pointsMm[0]);
    // index: 各区間の終点の番号。
    for (std::size_t index = 1; index < pointsMm.size(); ++index) {
        // delta: 区間の符号付き投影距離（実寸mm）。
        const double delta = along(axis, pointsMm[index]) - along(axis, pointsMm[index - 1]);
        if (!std::isfinite(delta) || (increasing ? delta : -delta) <= kAxisToleranceMm) return false;
    }
    return true;
}

/// @copydoc dimensionLinePosition
double dimensionLinePosition(DimensionAxis axis, QPointF firstMm, QPointF lastMm, double offsetMm)
{
    return (across(axis, firstMm) + across(axis, lastMm)) / 2 + offsetMm;
}

/// @copydoc dimensionExtension
QLineF dimensionExtension(DimensionAxis axis, QPointF pointMm, double linePositionMm,
                          double gapMm, double projectionMm, double scale, int previousSign)
{
    // delta: 測定点から寸法線までの符号付き距離（実寸mm）。
    const double delta = linePositionMm - across(axis, pointMm);
    // sign: 交点を越えて延長する方向。一致時は直前方向または上・右。
    const int sign = delta == 0 ? (previousSign < 0 ? -1 : 1) : (delta < 0 ? -1 : 1);
    // unit: 補助線の方向ベクトル。
    const QPointF unit = axis == DimensionAxis::Horizontal ? QPointF(0, sign) : QPointF(sign, 0);
    // gap: 測定点から交点までに制限した開始間隔（実寸mm）。
    const double gap = std::min(gapMm * scale, std::abs(delta));
    return {pointMm + unit * gap, pointMm + unit * (std::abs(delta) + projectionMm * scale)};
}

/// @copydoc formatDimension
DimensionLabel formatDimension(double distanceMm, const DimensionFormat &format)
{
    if (!format.showValue) return {{}, format.note};
    // divisor: 実寸mmを表示単位へ換算する除数。
    double divisor = 1;
    // symbol: 表示単位の記号。
    QString symbol = QStringLiteral("mm");
    if (format.unit == DimensionUnit::Centimeter) {
        divisor = 10;
        symbol = QStringLiteral("cm");
    } else if (format.unit == DimensionUnit::Meter) {
        divisor = 1000;
        symbol = QStringLiteral("m");
    }
    // decimals: 固定表示に使用する小数点以下の桁数。
    const int decimals = std::clamp(format.decimals, 0, 6);
    // factor: 表示単位で指定桁に四捨五入するための倍率。
    const double factor = std::pow(10.0, decimals);
    // rounded: 表示だけに使用する丸め済み数値。
    const double rounded = std::round(distanceMm * factor / divisor) / factor;
    // value: 数値の前後に単位・付加文字列を指定の順に連結する。
    QString value = format.prefix + QString::number(rounded, 'f', decimals);
    if (format.showUnit) value += QLatin1Char(' ') + symbol;
    if (!format.suffix.isEmpty()) value += QLatin1Char(' ') + format.suffix;
    return {value, format.note};
}

/// @copydoc operator==(const DimensionReference &, const DimensionReference &)
bool operator==(const DimensionReference &first, const DimensionReference &second)
{
    return first.shapeId == second.shapeId && first.kind == second.kind && first.role == second.role
        && first.firstVertex == second.firstVertex && first.lastVertex == second.lastVertex;
}

namespace {
/// @brief 補助線の明示設定（未設定と0・OFFを含む）を比較する。
bool equalExtension(const DimensionExtensionOverride &a, const DimensionExtensionOverride &b)
{
    return a.visible == b.visible && a.dotted == b.dotted && a.gapMm == b.gapMm
        && a.projectionMm == b.projectionMm;
}

/// @brief 文字ブロックの位置補正・回転・反転を比較する。
bool equalText(const DimensionTextOverride &a, const DimensionTextOverride &b)
{
    return a.offsetMm.x() == b.offsetMm.x() && a.offsetMm.y() == b.offsetMm.y()
        && a.rotation == b.rotation && a.flipped == b.flipped;
}
}

/// @copydoc operator==(const DimensionGeometry &, const DimensionGeometry &)
bool operator==(const DimensionGeometry &first, const DimensionGeometry &second)
{
    if (first.chain != second.chain || first.arrowMarker != second.arrowMarker
        || first.markerSizeMm != second.markerSizeMm || first.axis != second.axis || first.offsetMm != second.offsetMm || first.preset != second.preset
        || !equalExtension(first.extension, second.extension) || !equalText(first.text, second.text)
        || first.segmentText.size() != second.segmentText.size()
        || first.segmentIds != second.segmentIds || first.points.size() != second.points.size()) return false;
    // index: 安定した点IDと座標を入力順に比較する位置。
    for (std::size_t index = 0; index < first.points.size(); ++index) {
        // a/b: 同じ番号の測定点と描画方向。
        const auto &a = first.points[index];
        const auto &b = second.points[index];
        if (a.id != b.id || a.positionMm.x() != b.positionMm.x()
            || a.positionMm.y() != b.positionMm.y() || !(a.reference == b.reference) || !equalExtension(a.extension, b.extension)
            || a.extensionSign != b.extensionSign) return false;
    }
    // entry: 同じ区間IDに明示された外観差分を比較する位置。
    for (auto entry = first.segmentText.cbegin(); entry != first.segmentText.cend(); ++entry) {
        const auto other = second.segmentText.constFind(entry.key()); // 相手の区間の設定。
        if (other == second.segmentText.cend() || !equalText(entry.value(), other.value())) return false;
    }
    // a/b: 比較する二つの表示設定。
    const auto &a = first.format;
    const auto &b = second.format;
    return a.unit == b.unit && a.decimals == b.decimals && a.showUnit == b.showUnit
        && a.showValue == b.showValue && a.prefix == b.prefix && a.suffix == b.suffix && a.note == b.note;
}

/// @copydoc updateDimensionExtensionSigns
void updateDimensionExtensionSigns(DimensionGeometry &geometry)
{
    if (geometry.points.size() < 2) return;
    // line: 現在の寸法線の配置座標（実寸mm）。
    const double line = dimensionLinePosition(geometry.axis, geometry.points.front().positionMm,
                                             geometry.points.back().positionMm, geometry.offsetMm);
    // point: 補助線方向が一致時に復元される測定点。
    for (auto &point : geometry.points) {
        // delta: 寸法線までの符号付き距離（実寸mm）。
        const double delta = line - across(geometry.axis, point.positionMm);
        if (delta != 0) point.extensionSign = delta < 0 ? -1 : 1;
    }
}
