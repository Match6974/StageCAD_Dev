/**
 * @file dimensiongeometry.h
 * @brief 縦横寸法の方向、投影距離、配置、表示書式を定義する。
 */
#ifndef DIMENSIONGEOMETRY_H
#define DIMENSIONGEOMETRY_H

#include <QLineF>
#include <QString>
#include <vector>
#include <optional>

/// @brief 寸法値を測るCAD座標軸。
enum class DimensionAxis { Horizontal, Vertical };
/// @brief 寸法値の表示単位。内部測定値は実寸mm。
enum class DimensionUnit { Millimeter, Centimeter, Meter };

/// @brief 作成時に寸法ごとにコピーされ、全区間で共通の表示設定。
struct DimensionFormat
{
    DimensionUnit unit = DimensionUnit::Millimeter; // 換算後の表示単位。
    int decimals = 0; // 小数点以下の固定桁数（0〜6）。
    bool showUnit = false; // 数値の直後に単位記号を表示する。
    bool showValue = true; // 数値と接頭辞・接尾辞・単位の表示可否。
    QString prefix; // 数値の前に連結する文字列。
    QString suffix; // 数値または単位の後に付ける文字列。
    QString note; // 数値とは独立した注記。
};

/// @brief 描画時に組み立てる文字ブロック。
struct DimensionLabel
{
    QString value; // 接頭辞から接尾辞まで。数値を隠す場合は空。
    QString note; // 独立した下段の注記。valueが空なら一段目に表示する。
};

/// @brief v1.2 D-01の同軸判定と画面上のヒステリシスを適用する。
/// @param firstMm 測定始点（実寸mm）。
/// @param lastMm 測定終点（実寸mm）。
/// @param cursorFromMidpointPx 中点からカーソルまでの画面上の差（px）。
/// @param previous 境界付近で維持する直前の方向。
std::optional<DimensionAxis> dimensionDirection(QPointF firstMm, QPointF lastMm,
                                                QPointF cursorFromMidpointPx,
                                                std::optional<DimensionAxis> previous = {});

/// @brief 確定軸に沿う投影距離を実寸mmで返す。作成後のゼロや逆転を許容する。
/// @param axis 確定した寸法方向。
/// @param firstMm 測定始点（実寸mm）。
/// @param lastMm 測定終点（実寸mm）。
double dimensionDistance(DimensionAxis axis, QPointF firstMm, QPointF lastMm);

/// @brief 入力順の点列が有効な新規寸法の区間を構成するか検証する。
/// @param axis 確定した寸法方向。
/// @param pointsMm 測定点の入力順（実寸mm）。
bool canCreateDimension(DimensionAxis axis, const std::vector<QPointF> &pointsMm);

/// @brief 最初と最後の測定点の中点を基準に、配置軸の座標を返す。
/// @param axis 確定した寸法方向。
/// @param firstMm 最初の測定点（実寸mm）。
/// @param lastMm 最後の測定点（実寸mm）。
/// @param offsetMm 中点からの符号付きオフセット（実寸mm）。
double dimensionLinePosition(DimensionAxis axis, QPointF firstMm, QPointF lastMm, double offsetMm);

/// @brief 測定点と交点から、開始間隔をクランプした補助線を求める。
/// @param axis 確定した寸法方向。
/// @param pointMm 補助線を引く測定点（実寸mm）。
/// @param linePositionMm 寸法線の絶対配置座標（実寸mm）。
/// @param gapMm 開始間隔（用紙mm）。
/// @param projectionMm 突出量（用紙mm）。
/// @param scale 用紙mmから実寸mmへの換算倍率。
/// @param previousSign 測定点が寸法線と一致したときの直前方向。未設定は0。
QLineF dimensionExtension(DimensionAxis axis, QPointF pointMm, double linePositionMm,
                          double gapMm, double projectionMm, double scale, int previousSign);

/// @brief 寸法値の単位を換算し、四捨五入・固定桁・注記を反映する。
/// @param distanceMm 未丸めの測定値（実寸mm）。
/// @param format 寸法に適用された表示設定。
DimensionLabel formatDimension(double distanceMm, const DimensionFormat &format);

#endif
