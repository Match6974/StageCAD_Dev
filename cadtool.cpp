/**
 * @file cadtool.cpp
 * @brief 作図モードごとの点入力から、確定候補とプレビューを生成する。
 */
#include "cadtool.h"

#include <array>
#include <cmath>
#include <limits>

namespace {

/// @brief 始点を基準に、最も近い許可角度へ終点を射影する。入出力は実寸mm。
/// @param first 用紙中心基準の実寸座標（mm）。
/// @param point 用紙中心基準の実寸座標（mm）。
QPointF constrainedLinePoint(QPointF first, QPointF point)
{
    // pi: 度とラジアンの変換に使う円周率。
    constexpr double pi = 3.14159265358979323846;
    // delta: 開始位置から加える移動量（実寸mm）。
    const QPointF delta = point - first;
    if (delta.isNull()) return point;
    // angle: 線分または候補方向の角度（ラジアン、テスト入力では度）。
    const double angle = std::atan2(delta.y(), delta.x());
    // angles: Shiftで許可する全象限の角度一覧（度）。
    const std::array<int, 16> angles = {0, 30, 45, 60, 90, 120, 135, 150,
                                      180, 210, 225, 240, 270, 300, 315, 330};
    // nearest: 現在までに見つかった最も近い許可角度（ラジアン）。
    // difference: 候補角度との最小の差（ラジアン）。
    double nearest = 0, difference = std::numeric_limits<double>::max();
    // degrees: 許可方向を走査するときの角度（度）。
    for (const int degrees : angles) {
        // candidate: 比較対象の許可角度またはツールボタン。
        const double candidate = degrees * pi / 180;
        // distance: 候補方向との角度差の絶対値（ラジアン）。
        const double distance = std::abs(std::remainder(angle - candidate, 2 * pi));
        if (distance < difference) { nearest = candidate; difference = distance; }
    }
    // direction: 選んだ許可角度の単位方向ベクトル。
    const QPointF direction(std::cos(nearest), std::sin(nearest));
    // projected: 線分を許可方向へ射影した長さ（実寸mm）。
    const double projected = delta.x() * direction.x() + delta.y() * direction.y();
    return first + direction * projected;
}

/// @brief 始点と終点で作成する図形の共通手順。
class TwoPointTool : public CadTool
{
public:
    /// @copydoc CadTool::submit
    DraftResult submit(ToolInput input) override
    {
        if (points().isEmpty()) {
            appendPoint(input.pointMm);
            return {DraftResult::Status::Staged, {}};
        }
        // second: 角度制限を反映した終点の候補（実寸mm）。
        const QPointF second = endPoint(input.pointMm, input.constrainLine);
        if (!ShapeData::validPoint(second)) {
            return {DraftResult::Status::InvalidPoint, {}};
        }
        return {DraftResult::Status::Ready, geometry(points().first(), second)};
    }

    /// @copydoc CadTool::preview
    std::optional<ShapeGeometry> preview(bool constrainLine) const override
    {
        if (points().isEmpty() || !hover()) {
            return std::nullopt;
        }
        return geometry(points().first(), endPoint(*hover(), constrainLine));
    }

private:
    /// @brief 入力から、実寸のローカル形状を組み立てる。
    /// @param first 指定済みの始点（実寸mm）。
    /// @param second 終点の候補（実寸mm）。
    virtual ShapeGeometry geometry(QPointF first, QPointF second) const = 0;
    /// @brief ツール固有の終点補正を適用する。
    /// @param second 終点の候補（実寸mm）。
    /// @param constrained 角度制限の入力が有効ならtrue。
    virtual QPointF endPoint(QPointF second, bool constrained) const
    {
        Q_UNUSED(constrained);
        return second;
    }
};

/// @brief 線分の生成とShiftによる方向制限を担当する。
class LineTool final : public TwoPointTool
{
    /// @copydoc TwoPointTool::geometry
    ShapeGeometry geometry(QPointF first, QPointF second) const override { return QLineF(first, second); }
    /// @copydoc TwoPointTool::endPoint
    QPointF endPoint(QPointF second, bool constrained) const override
    {
        return constrained ? constrainedLinePoint(points().first(), second) : second;
    }
};

/// @brief 対角点で四角形を作成する。
class RectangleTool final : public TwoPointTool
{
    /// @copydoc TwoPointTool::geometry
    ShapeGeometry geometry(QPointF first, QPointF second) const override { return QRectF(first, second).normalized(); }
};

/// @brief 中心点と円周上の点で円を作成する。
class CircleTool final : public TwoPointTool
{
    /// @copydoc TwoPointTool::geometry
    ShapeGeometry geometry(QPointF first, QPointF second) const override
    {
        return CircleGeometry{first, QLineF(first, second).length()};
    }
};

/// @brief 頂点を入力順に蓄積し、閉じられる多角形を返す。
class PolygonTool final : public CadTool
{
    /// @copydoc CadTool::submit
    DraftResult submit(ToolInput input) override
    {
        if (!points().isEmpty() && (input.pointMm == points().first() || input.pointMm == points().last())) {
            return {DraftResult::Status::DuplicateVertex, {}};
        }
        appendPoint(input.pointMm);
        return {DraftResult::Status::Staged, {}};
    }

    /// @copydoc CadTool::polygonToClose
    std::optional<QPolygonF> polygonToClose() const override
    {
        return ShapeData::validPolygon(points()) ? std::optional<QPolygonF>(points()) : std::nullopt;
    }
};

/// @brief 縦横寸法の作成中の入力、配置、一時履歴を管理する。
class DimensionTool final : public CadTool
{
public:
    /// @brief 作成モードを選び、空の一時履歴を初期化する。
    /// @param chain 直列寸法を作成する場合はtrue。
    explicit DimensionTool(bool chain) : m_chain(chain), m_history(1) {}

private:
    /// @brief 一時履歴に保持する入力操作後の状態。
    struct State
    {
        QPolygonF points; // 現在までに入力した実寸測定点。
        std::vector<std::optional<DimensionReference>> references; // 頂点と同じ順の連動参照。
        std::optional<DimensionAxis> axis; // 配置確定後の方向。
        double placementMm = 0; // 配置確定後の絶対位置（実寸mm）。
    };

    /// @copydoc CadTool::submit
    DraftResult submit(ToolInput input) override
    {
        if (points().size() < 2) {
            if (!points().isEmpty() && !dimensionDirection(points().first(), input.pointMm, {})) {
                return {DraftResult::Status::InvalidPoint, {}};
            }
            appendPoint(input.pointMm);
            m_references.push_back(input.reference);
            m_axis.reset();
            record();
            return {DraftResult::Status::Staged, {}};
        }
        if (m_fixedAxis) {
            if (!appendSegment(input)) return {DraftResult::Status::InvalidPoint, {}};
            return {DraftResult::Status::Staged, {}};
        }
        pointerMoved(input);
        if (!m_axis || !canCreateDimension(*m_axis, {points().first(), points().last()})) {
            return {DraftResult::Status::InvalidPoint, {}};
        }
        // placement: 第三点が指定する共通の絶対位置（実寸mm）。
        const double placement = *m_axis == DimensionAxis::Horizontal ? input.pointMm.y() : input.pointMm.x();
        if (!m_chain) return {DraftResult::Status::Ready, geometry(*m_axis, placement, true)};
        m_fixedAxis = m_axis;
        m_placementMm = placement;
        record();
        return {DraftResult::Status::Staged, {}};
    }

    /// @copydoc CadTool::pointerMoved
    void pointerMoved(ToolInput input) override
    {
        CadTool::pointerMoved(input);
        if (points().size() != 2 || !hover() || m_fixedAxis) return;
        // midpoint: 両測定点の中点（実寸mm）。
        const QPointF midpoint = (points().first() + points().last()) / 2;
        // relativePx: 方向判定に使う中点とカーソルの画面距離成分。
        const QPointF relativePx = input.worldToViewport.map(input.pointMm)
            - input.worldToViewport.map(midpoint);
        m_axis = dimensionDirection(points().first(), points().last(), relativePx, m_axis);
    }

    /// @copydoc CadTool::cancel
    void cancel() override
    {
        CadTool::cancel();
        m_axis.reset();
        m_fixedAxis.reset();
        m_placementMm = 0;
        m_references.clear();
        m_history.assign(1, State{});
        m_index = 0;
    }

    /// @copydoc CadTool::acceptsDimensionSnap
    bool acceptsDimensionSnap() const override { return points().size() < 2 || m_fixedAxis.has_value(); }

    /// @copydoc CadTool::hasDraftHistory
    bool hasDraftHistory() const override { return m_history.size() > 1; }

    /// @copydoc CadTool::canRestoreDraft
    bool canRestoreDraft(bool redo) const override
    {
        return redo ? m_index + 1 < m_history.size() : m_index > 0;
    }

    /// @copydoc CadTool::restoreDraft
    bool restoreDraft(bool redo) override
    {
        if (!canRestoreDraft(redo)) return false;
        if (redo) ++m_index;
        else --m_index;
        // state: 復元する入力操作後の点列と配置。
        const auto &state = m_history[m_index];
        restorePoints(state.points);
        m_references = state.references;
        m_axis = state.axis;
        m_fixedAxis = state.axis;
        m_placementMm = state.placementMm;
        return true;
    }

    /// @copydoc CadTool::finishDimension
    std::optional<DimensionGeometry> finishDimension(std::optional<ToolInput> finalPoint) override
    {
        if (!m_fixedAxis) return std::nullopt;
        // 最終クリックが既に登録された点を指す場合は再登録しない。
        if (finalPoint && finalPoint->pointMm != points().last() && !appendSegment(*finalPoint)) {
            return std::nullopt;
        }
        return geometry(*m_fixedAxis, m_placementMm, true);
    }

    /// @copydoc CadTool::preview
    std::optional<ShapeGeometry> preview(bool constrainLine) const override
    {
        Q_UNUSED(constrainLine);
        if (m_fixedAxis) {
            auto result = geometry(*m_fixedAxis, m_placementMm, false);
            if (hover()) {
                std::vector<QPointF> candidate(points().begin(), points().end());
                candidate.push_back(*hover());
                if (canCreateDimension(*m_fixedAxis, candidate)) {
                    result.points.push_back({{}, *hover()});
                    result.offsetMm = m_placementMm - dimensionLinePosition(*m_fixedAxis, candidate.front(),
                                                                             candidate.back(), 0);
                }
            }
            return result;
        }
        if (!m_axis || !hover() || points().size() != 2) return std::nullopt;
        return geometry(*m_axis, *m_axis == DimensionAxis::Horizontal ? hover()->y() : hover()->x(), false);
    }

    /// @brief 逆行・ゼロ投影を検証し、最後に測定点を追加する。
    /// @param input 追加する実寸測定点と連動候補。
    bool appendSegment(ToolInput input)
    {
        const QPointF pointMm = input.pointMm; // 追加する点の実寸座標。
        if (!ShapeData::validPoint(pointMm)) return false;
        // candidate: 現行の測定順序を保つ仮の点列。
        std::vector<QPointF> candidate(points().begin(), points().end());
        candidate.push_back(pointMm);
        if (!canCreateDimension(*m_fixedAxis, candidate)) return false;
        appendPoint(pointMm);
        m_references.push_back(input.reference);
        record();
        return true;
    }

    /// @brief 新規入力の状態を記録し、一時Redo分岐を破棄する。
    void record()
    {
        m_history.resize(m_index + 1);
        m_history.push_back({points(), m_references, m_fixedAxis, m_placementMm});
        ++m_index;
    }

    /// @brief 点列と絶対配置から標準・直列で共通の形状を構成する。
    /// @param axis 寸法方向。
    /// @param placement 寸法線の絶対位置（実寸mm）。
    /// @param allocateIds 確定時は測定点と区間へ識別子を割り当てる。
    DimensionGeometry geometry(DimensionAxis axis, double placement, bool allocateIds) const
    {
        // result: 配置を相対オフセットに分離した寸法候補。
        DimensionGeometry result;
        result.axis = axis;
        result.chain = m_chain;
        // point: 入力順を維持する測定点（実寸mm）。
        for (const QPointF point : points()) {
            if (allocateIds && !result.points.empty()) result.segmentIds.push_back(QUuid::createUuid());
            result.points.push_back({allocateIds ? QUuid::createUuid() : QUuid{}, point,
                                     m_references[result.points.size()]});
        }
        result.offsetMm = placement - dimensionLinePosition(axis, points().first(), points().last(), 0);
        return result;
    }

    bool m_chain; // 直列寸法モード。
    std::optional<DimensionAxis> m_axis; // 配置プレビューで最後に選んだ方向。
    std::optional<DimensionAxis> m_fixedAxis; // 三点確定後に維持する直列の方向。
    double m_placementMm = 0; // 直列を作成中の絶対配置（実寸mm）。
    std::vector<std::optional<DimensionReference>> m_references; // 現在の点列の連動候補。
    std::vector<State> m_history; // 通常の文書履歴から独立した未確定入力履歴。
    std::size_t m_index = 0; // 現在の一時履歴位置。
};

/// @brief 文字入力を開始する基準点を受け付ける。
class TextTool final : public CadTool
{
    /// @copydoc CadTool::submit
    DraftResult submit(ToolInput input) override
    {
        Q_UNUSED(input);
        return {DraftResult::Status::TextAnchor, {}};
    }
};

} // namespace

/// @copydoc CadTool::setHover
void CadTool::setHover(std::optional<QPointF> point) { m_hover = point; }

/// @copydoc CadTool::pointerMoved
void CadTool::pointerMoved(ToolInput input)
{
    setHover(ShapeData::validPoint(input.pointMm) ? std::optional<QPointF>(input.pointMm) : std::nullopt);
}

/// @copydoc CadTool::cancel
void CadTool::cancel()
{
    m_points.clear();
    m_hover.reset();
}

/// @copydoc CadTool::removeLastPoint
void CadTool::removeLastPoint()
{
    if (!m_points.isEmpty()) {
        m_points.removeLast();
    }
}

/// @copydoc CadTool::appendPoint
void CadTool::appendPoint(QPointF pointMm)
{
    m_points.append(pointMm);
    m_hover = pointMm;
}

/// @copydoc CadTool::restorePoints
void CadTool::restorePoints(QPolygonF points)
{
    m_points = std::move(points);
    m_hover.reset();
}

/// @copydoc CadTool::canRestoreDraft
bool CadTool::canRestoreDraft(bool redo) const { Q_UNUSED(redo); return false; }

/// @copydoc CadTool::restoreDraft
bool CadTool::restoreDraft(bool redo) { Q_UNUSED(redo); return false; }

/// @copydoc CadTool::finishDimension
std::optional<DimensionGeometry> CadTool::finishDimension(std::optional<ToolInput> finalPoint)
{
    Q_UNUSED(finalPoint);
    return std::nullopt;
}

/// @copydoc CadTool::polygonToClose
std::optional<QPolygonF> CadTool::polygonToClose() const { return std::nullopt; }

/// @copydoc CadTool::preview
std::optional<ShapeGeometry> CadTool::preview(bool constrainLine) const
{
    Q_UNUSED(constrainLine);
    return std::nullopt;
}

/// @copydoc makeCadTool
std::unique_ptr<CadTool> makeCadTool(DrawingTool tool, bool chainDimension)
{
    switch (tool) {
    case DrawingTool::Line: return std::make_unique<LineTool>();
    case DrawingTool::Rectangle: return std::make_unique<RectangleTool>();
    case DrawingTool::Circle: return std::make_unique<CircleTool>();
    case DrawingTool::Polygon: return std::make_unique<PolygonTool>();
    case DrawingTool::Dimension: return std::make_unique<DimensionTool>(chainDimension);
    case DrawingTool::Text: return std::make_unique<TextTool>();
    default: return nullptr;
    }
}
