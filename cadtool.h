/**
 * @file cadtool.h
 * @brief 作図ツールが保持する未確定状態と入力の結果を定義する。
 */
#ifndef CADTOOL_H
#define CADTOOL_H

#include "drawingtool.h"
#include "shapedata.h"

#include <memory>
#include <optional>

/// @brief 作図ツールへ渡す、画面から変換済みの入力。
struct ToolInput
{
    QPointF pointMm; // 指定点の実寸座標（mm）。
    bool constrainLine = false; // 直線の角度を制限する入力。
    QTransform worldToViewport; // 実寸から画面pxへの変換。
    std::optional<DimensionReference> reference; // 寸法測定点の連動候補。
};

/// @brief 点入力の結果。文書への登録や文字入力は呼び出し側が実行する。
struct DraftResult
{
    /// @brief 入力を受け付けた結果、または拒否理由。
    enum class Status { Staged, Ready, TextAnchor, DuplicateVertex, InvalidPoint };
    Status status; // 呼び出し側が実行する処理を決める結果。
    std::optional<ShapeGeometry> geometry; // Readyの場合の登録候補。
};

/// @brief 作図モードの未確定状態。文書や描画アイテムを所有しない。
class CadTool
{
public:
    /// @brief 派生ツールの作業状態を解放する。
    virtual ~CadTool() = default;

    /// @brief 点を指定し、必要な情報が揃えば登録候補を返す。
    /// @param input 実寸座標と修飾キーから作った入力。
    virtual DraftResult submit(ToolInput input) = 0;

    /// @brief 未確定の描画点を順に参照する。
    const QPolygonF &points() const { return m_points; }
    /// @brief 未確定のカーソル位置を返す。無効または画面外では空。
    std::optional<QPointF> hover() const { return m_hover; }
    /// @brief 未確定カーソル位置を更新する。
    /// @param point 実寸mmの点。プレビューを消す場合は空。
    void setHover(std::optional<QPointF> point);
    /// @brief カーソル位置に応じて配置の候補を更新する。
    /// @param input カーソルの実寸座標と画面変換。
    virtual void pointerMoved(ToolInput input);
    /// @brief 未確定の点とカーソル位置を破棄する。
    virtual void cancel();
    /// @brief 寸法の一時履歴が文書履歴に優先するかを返す。
    virtual bool acceptsDimensionSnap() const { return false; }
    /// @brief 寸法の一時履歴が文書履歴に優先するかを返す。
    virtual bool hasDraftHistory() const { return false; }
    /// @brief 寸法の一時履歴を指定方向に操作できるかを返す。
    /// @param redo trueならやり直し、falseなら取り消し。
    virtual bool canRestoreDraft(bool redo) const;
    /// @brief 寸法の未確定入力操作を一段復元する。
    /// @param redo trueならやり直し、falseなら取り消し。
    virtual bool restoreDraft(bool redo);
    /// @brief 配置済みの直列寸法を確定候補として返す。
    /// @param finalPoint ダブルクリックで追加する場合の最終点。右クリック時は空。
    virtual std::optional<DimensionGeometry> finishDimension(std::optional<ToolInput> finalPoint);
    /// @brief 直前の頂点を取り消す。作図中の多角形だけで呼ぶ。
    void removeLastPoint();
    /// @brief 多角形を閉じるための有効な候補を取得する。
    virtual std::optional<QPolygonF> polygonToClose() const;
    /// @brief 現在のカーソル位置を使った図形のプレビューを取得する。
    /// @param constrainLine 直線のプレビューに角度制限を適用する。
    virtual std::optional<ShapeGeometry> preview(bool constrainLine) const;

protected:
    /// @brief 未確定頂点を追加し、ホバー位置を同じ点に揃える。
    /// @param pointMm 指定点の実寸座標（mm）。
    void appendPoint(QPointF pointMm);
    /// @brief 履歴に保存した点列で未確定点を置き換える。
    /// @param points 入力順の測定点（実寸mm）。
    void restorePoints(QPolygonF points);

private:
    QPolygonF m_points; // 確定前の指定点を入力順に保持する（実寸mm）。
    std::optional<QPointF> m_hover; // カーソルが示す未確定位置（実寸mm）。
};

/// @brief 図形を作成するツールを生成する。選択・パン等ならnullptrを返す。
/// @param tool 選択中のツールの種類。
/// @param chainDimension 寸法ツールを直列モードにする。
std::unique_ptr<CadTool> makeCadTool(DrawingTool tool, bool chainDimension = false);

#endif
