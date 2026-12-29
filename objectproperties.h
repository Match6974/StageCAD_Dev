/**
 * @file objectproperties.h
 * @brief 形状プロパティの識別子、表示用の値、編集要求を定義する。
 */
#ifndef OBJECTPROPERTIES_H
#define OBJECTPROPERTIES_H

#include "shapedata.h"

class DrawingDocument;

/// @brief 表示名や単位と独立した形状プロパティの識別子。
enum class PropertyId {
    StartX, StartY, EndX, EndY, Length, Angle, ///< 直線（座標・長さはmm、角度は度）。
    OriginX, OriginY, Width, Height, RectangleAngle, ///< 配置基準と寸法（角度以外はmm）。
    CenterX, CenterY, Radius, Diameter, ArcStart, ArcSweep, ///< 円・円弧（角度以外はmm）。
    VertexX, VertexY, ///< 選択頂点の座標（mm）。
    Unknown ///< 対応しない入力欄。
};

/// @brief 選択中の基準点と頂点。ウィジェットを保持しない。
struct PropertyContext
{
    QPointF anchor; // 0〜1で表す固定点の比率。
    qsizetype vertexIndex = 0; // 選択頂点の0始まりの位置。
};

/// @brief 表示・編集に使う丸め前のプロパティ値。
struct NumericProperty
{
    PropertyId id; // 項目の意味を表す識別子。
    double value; // 実寸mmまたは度。
};

/// @brief 型に応じた数値項目と読み取り値を提供する。
class PropertyProvider
{
public:
    /// @brief 図形の数値編集項目を表示順で取得する。
    /// @param shape 文書から取得した図形の値。
    /// @param context 基準点と表示対象の頂点。
    static QList<NumericProperty> values(const ShapeData &shape, PropertyContext context);
};

/// @brief プロパティの変更要求に対する結果。文言はUIが決める。
enum class PropertyEditResult {
    Applied, Unsupported, InvalidDimension, InvalidArc, ZeroExtent, InvalidLength, InvalidShape
};

/// @brief 多角形の頂点に適用する編集操作。
enum class VertexEdit { Insert, Remove, Reverse };

/// @brief 変更候補を一つ構成し、文書の検証と履歴へ渡す。
class PropertyEditor
{
public:
    /// @brief 指定した数値項目を文書へ適用する。
    /// @param document 確定を担当する文書。
    /// @param shape 編集対象の最新値。確定済み図形のUUID・所属を保持する。
    /// @param id 編集する数値項目。
    /// @param value 変換済みの実寸mmまたは度。
    /// @param context 固定点と選択頂点。
    static PropertyEditResult apply(DrawingDocument &document, const ShapeData &shape,
                                    PropertyId id, double value, PropertyContext context);
    /// @brief 頂点の追加・削除・逆順化を一操作として適用する。
    /// @param document 確定を担当する文書。
    /// @param shape 編集対象の多角形。
    /// @param action 実行する操作。
    /// @param vertexIndex 現在の頂点。成功時に移動後の頂点番号を返す。
    static PropertyEditResult editVertex(DrawingDocument &document, ShapeData shape,
                                         VertexEdit action, qsizetype &vertexIndex);
    /// @brief 頂点を変えずに多角形の開閉状態を更新する。
    /// @param document 確定を担当する文書。
    /// @param shape 編集対象の多角形。
    /// @param closed 終点と始点を結ぶ場合はtrue。
    static bool setPolygonClosed(DrawingDocument &document, ShapeData shape, bool closed);
    /// @brief 実寸の基準点を維持して文字揃えと字形を更新する。
    /// @param document 確定を担当する文書。
    /// @param shape 編集対象の文字。
    /// @param horizontal 変更後の水平揃え。
    /// @param vertical 変更後の垂直揃え。
    static bool setTextAlignment(DrawingDocument &document, ShapeData shape,
                                 TextHorizontalAlignment horizontal, TextVerticalAlignment vertical);
};

#endif
