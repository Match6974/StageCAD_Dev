/**
 * @file dimensiongeometry.h
 * @brief 縦横寸法の方向、投影距離、配置、表示書式を定義する。
 */
#ifndef DIMENSIONGEOMETRY_H
#define DIMENSIONGEOMETRY_H

#include <QHash>
#include <QLineF>
#include <QUuid>
#include <QPainterPath>
#include <QString>
#include <vector>
#include <optional>

/// @brief 寸法値を測るCAD座標軸。
enum class DimensionAxis { Horizontal, Vertical };
/// @brief 寸法値の表示単位。内部測定値は実寸mm。
enum class DimensionUnit { Millimeter, Centimeter, Meter };
/// @brief 版付き固定規格の識別子。名称は表示時に解決する。
enum class DimensionPreset { StageCadV1, JisStyleV1, IsoStyleV1 };
/// @brief 文字ブロックの描画方向。
enum class DimensionTextRotation { Horizontal, Along, HorizontalOrVertical };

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

/// @brief 図形のどの測定点を参照するかを表す種別。
enum class DimensionTargetKind { Line, Rectangle, Circle, PolygonVertex, PolygonEdge };

/// @brief 図形UUIDと安定した図形内の測定点指定。
struct DimensionReference
{
    QUuid shapeId; // 連動対象の図形UUID。
    DimensionTargetKind kind; // 参照先の図形と測定点の分類。
    int role = 0; // 線の端点や円の方位など、形状に固有の役割。
    QUuid firstVertex; // 多角形の頂点または辺の一端。
    QUuid lastVertex; // 多角形の辺の他端。単独頂点では空。
};

/// @brief 二つの参照が同じ図形内の候補を指すか確認する。
/// @param first 比較元の参照。
/// @param second 比較先の参照。
bool operator==(const DimensionReference &first, const DimensionReference &second);

/// @brief 測定点の補助線に対する明示的な設定。空は継承。
struct DimensionExtensionOverride
{
    std::optional<bool> visible; // 明示的なOFFも保持する。
    std::optional<bool> dotted; // 点線または実線の明示設定。
    std::optional<double> gapMm; // 開始間隔（用紙mm）。
    std::optional<double> projectionMm; // 突出量（用紙mm）。
};

/// @brief 寸法値と注記のブロックに適用する区間別設定。
struct DimensionTextOverride
{
    QPointF offsetMm; // 寸法軸方向と直角方向の補正（用紙mm）。
    std::optional<DimensionTextRotation> rotation; // 空なら共通設定を使う。
    std::optional<bool> flipped; // 空なら共通設定を使う。
};

/// @brief 寸法内で識別できる測定点。
struct DimensionPoint
{
    QUuid id; // 点の安定した識別子。
    QPointF positionMm; // 配置移動量を加える前の測定点（実寸mm）。
    std::optional<DimensionReference> reference; // 非連動点では未設定。
    DimensionExtensionOverride extension; // 共有点の個別補助線設定。
    int extensionSign = 0; // 一致時に使用する直前の補助線方向。未設定は0。
};

/// @brief 標準・直列寸法で共有する確定状態。
struct DimensionGeometry
{
    bool chain = false; // 1区間でも直列モードで作成した寸法を識別する。
    std::optional<bool> arrowMarker; // 未指定なら適用中の規格に従う。
    std::optional<double> markerSizeMm; // 用紙上の丸半径または矢印長。
    DimensionAxis axis = DimensionAxis::Horizontal; // 確定後に維持する測定方向。
    std::vector<DimensionPoint> points; // 入力順で保持する共有測定点。
    std::vector<QUuid> segmentIds; // 隣接する測定点間の安定した区間ID。
    double offsetMm = 0; // 最初と最後の点の中点からの符号付き実寸mm。
    DimensionPreset preset = DimensionPreset::StageCadV1; // 適用中の規格と版。
    DimensionExtensionOverride extension; // 全測定点に適用する共通設定。
    DimensionTextOverride text; // 全区間が継承する共通設定。
    QHash<QUuid, DimensionTextOverride> segmentText; // 区間IDごとの外観指定。
    DimensionFormat format; // 全区間で共通の表示設定。
};

/// @brief 履歴用に測定点・区間・配置・表示設定を比較する。
/// @param first 変更前の状態。
/// @param second 変更後の状態。
bool operator==(const DimensionGeometry &first, const DimensionGeometry &second);

/// @brief 現在の配置と測定点の関係から補助線の有効方向を記録する。
/// @param geometry 配置・測定点を確定した寸法候補。
void updateDimensionExtensionSigns(DimensionGeometry &geometry);

/// @brief 実寸座標で描画・ヒット判定に使う寸法パスを作る。
/// @param geometry 配置前の寸法形状。
/// @param scale 用紙mmから実寸mmへの換算倍率。
QPainterPath dimensionPath(const DimensionGeometry &geometry, double scale);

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
