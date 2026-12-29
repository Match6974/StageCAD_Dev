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

/// @copydoc CadTool::polygonToClose
std::optional<QPolygonF> CadTool::polygonToClose() const { return std::nullopt; }

/// @copydoc CadTool::preview
std::optional<ShapeGeometry> CadTool::preview(bool constrainLine) const
{
    Q_UNUSED(constrainLine);
    return std::nullopt;
}

/// @copydoc makeCadTool
std::unique_ptr<CadTool> makeCadTool(DrawingTool tool)
{
    switch (tool) {
    case DrawingTool::Line: return std::make_unique<LineTool>();
    case DrawingTool::Rectangle: return std::make_unique<RectangleTool>();
    case DrawingTool::Circle: return std::make_unique<CircleTool>();
    case DrawingTool::Polygon: return std::make_unique<PolygonTool>();
    case DrawingTool::Text: return std::make_unique<TextTool>();
    default: return nullptr;
    }
}
