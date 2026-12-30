/**
 * @file scenesynchronizer.cpp
 * @brief 確定図形の表示差分、重ね順、画面上の選択判定を実装する。
 */
#include "scenesynchronizer.h"
#include "cadobject.h"
#include "drawingdocument.h"
#include "drawingview.h"

#include <QGraphicsItem>
#include <QGraphicsScene>
#include <QPainter>
#include <QPainterPathStroker>
#include <QStyleOptionGraphicsItem>
#include <algorithm>

namespace {
/// @brief 標準アイテムの型と面描画を維持し、開いた形状だけを閉じずに描画する。シーンが所有する。
/// @tparam Base 円または多角形の標準描画アイテム。
template<class Base> class OpenShapeItem : public Base {
public:
    /// @brief 開閉状態とローカル実寸パスを同期する。
    /// @param path 描画する開いたパス（実寸mm）。
    /// @param open 面を塗らず、終点と始点を結ばないかどうか。
    void setOpenPath(const QPainterPath &path, bool open) { m_path = path; m_open = open; this->update(); }
    /// @brief 開いた形状のヒット領域には線幅だけを与える。
    QPainterPath shape() const override {
        if (!m_open) return Base::shape();
        // stroker: 開いた線だけをヒット対象にする生成器。
        QPainterPathStroker stroker; stroker.setWidth(this->pen().widthF()); return stroker.createStroke(m_path);
    }
    /// @brief 真円・閉多角形では標準描画、円弧・開多角形では線だけを描画する。
    /// @param painter Qtが所有する描画コンテキスト。
    /// @param option 選択状態などの描画情報。
    /// @param widget 描画先。所有権は取得しない。
    void paint(QPainter *painter,const QStyleOptionGraphicsItem *option,QWidget *widget) override {
        if (!m_open) { Base::paint(painter,option,widget); return; }
        painter->save(); painter->setPen(this->pen()); painter->setBrush(Qt::NoBrush); painter->drawPath(m_path);
        if (option->state & QStyle::State_Selected) {
            // selectionPen: ズームに依存しない選択枠用の画面線幅。
            QPen selectionPen(Qt::black,0,Qt::DashLine); painter->setPen(selectionPen); painter->drawRect(this->boundingRect());
        }
        painter->restore();
    }
private:
    // m_path: 終点と始点を結ばずに描画するローカル実寸形状。
    QPainterPath m_path;
    // m_open: 標準の塗りつぶし描画を使わない場合だけtrue。
    bool m_open = false;
};

/// @brief 画面上の線幅がズームで変化しない、確定図形用のペンを返す。
QPen shapePen()
{
    // pen: 画面上の線や選択マーカーに使う描画ペン。
    QPen pen(QColor("#182b3d"), 1.5); pen.setCosmetic(true); return pen;
}

/// @brief 確定した面図形に使う半透明の塗りを返す。
QBrush shapeBrush() { return QColor(95, 155, 215, 65); }
} // namespace

/// @copydoc SceneSynchronizer::SceneSynchronizer
SceneSynchronizer::SceneSynchronizer(const DrawingDocument &document, QGraphicsScene &scene)
    : m_document(document), m_scene(scene)
{
}

/// @copydoc SceneSynchronizer::apply
bool SceneSynchronizer::preview(const ShapeData &data)
{
    const auto entry = m_entries.constFind(data.id);
    if (entry == m_entries.cend()) return false;
    if (data.kind() == ShapeKind::Dimension) {
        if (auto *path = dynamic_cast<QGraphicsPathItem *>(entry->item))
            path->setPath(m_document.shapePath(data));
    }
    entry->item->setPos(data.positionMm);
    return true;
}

void SceneSynchronizer::apply(const QList<QUuid> &upserted, const QList<QUuid> &removed)
{
    // orderChanged: 描画順の変更またはアイテムの追加・削除があるときだけtrue。
    bool orderChanged = !removed.isEmpty();
    // id: 文書から削除されたアイテムのUUID。
    for (const QUuid &id : removed) {
        // item: 対応表と描画順から外す表示アイテム。
        auto *item = m_entries.take(id).item;
        m_textIds.remove(id);
        m_items.removeOne(item);
        delete item;
    }
    // id: 図形データを改めて投影するUUID。
    for (const QUuid &id : upserted) {
        orderChanged = sync(id) || orderChanged;
    }
    if (orderChanged) {
        updateOrder();
    }
}

/// @copydoc SceneSynchronizer::updateLayers
void SceneSynchronizer::updateLayers()
{
    // id: 縮尺と表示状態を正本から再評価する図形UUID。
    for (const QUuid &id : m_document.drawOrder()) {
        // previous: 前回同期した表示状態。
        const auto previous = m_entries.value(id);
        // object: 所属と図形種別を取得する読み取り専用参照。
        const auto *object = m_document.findObject(id);
        // owner: 所属レイヤー。文字の換算に縮尺を使用する。
        const auto owner = m_document.layer(object->layerId());
        // textScale: 現在の文字換算用縮尺分母。文字以外は比較しない。
        const double textScale = (object->kind() == ShapeKind::Text || object->kind() == ShapeKind::Dimension) && owner ? owner->scaleDenominator : 0;
        if (previous.item && (previous.visibility != m_document.effectiveLayerVisibility(object->layerId())
                             || previous.textScale != textScale)) {
            sync(id);
        }
    }
}

/// @copydoc SceneSynchronizer::updateOrder
void SceneSynchronizer::updateOrder()
{
    m_items.clear();
    // id: 文書の描画順に並ぶ図形UUID。
    for (const QUuid &id : m_document.drawOrder()) {
        // item: 描画順を割り当てるシーン上のアイテム。
        if (auto *item = m_entries.value(id).item) {
            item->setZValue(m_items.size());
            m_items.append(item);
        }
    }
}

/// @copydoc SceneSynchronizer::shapeId
QUuid SceneSynchronizer::shapeId(const QGraphicsItem *item) const
{
    if (!item) return {};
    // id: シーン側の識別子。対応表とも一致する場合だけ採用する。
    const auto id = item->data(DrawingView::ShapeIdRole).toUuid();
    return m_entries.value(id).item == item ? id : QUuid{};
}

/// @copydoc SceneSynchronizer::combinedBounds
QRectF SceneSynchronizer::combinedBounds(QRectF base) const
{
    // entry: 変更通知で同期した図形の確定境界（実寸mm）。
    for (const auto &entry : m_entries) {
        base = base.united(entry.boundsMm.adjusted(-1, -1, 1, 1));
    }
    return base;
}

/// @copydoc SceneSynchronizer::shapeAt
QGraphicsItem *SceneSynchronizer::shapeAt(QPoint pixel, const QTransform &viewportTransform) const
{
    // search: 画面上6pxの許容幅を含む候補範囲。
    const QRectF search(pixel.x() - 6, pixel.y() - 6, 12, 12);
    // candidates: Qtのシーン索引による粗い候補。正確な形状判定は後段で行う。
    const auto candidates = m_scene.items(viewportTransform.inverted().mapRect(search),
                                          Qt::IntersectsItemBoundingRect, Qt::DescendingOrder,
                                          viewportTransform);
    // top: 現在までにヒットした最上位のアイテム。
    QGraphicsItem *top = nullptr;
    // id: 字形外の行ボックスも選択できる文字UUID。
    for (const QUuid &id : m_textIds) {
        // entry: 確定境界とプレビュー位置を持つ文字アイテム。
        const auto entry = m_entries.value(id);
        if (!entry.item->isVisible() || !m_document.canEditShape(id)
            || (top && entry.item->zValue() <= top->zValue())) continue;
        // object: プレビューの移動量を算出する確定図形。
        const auto *object = m_document.findObject(id);
        // bounds: 現在の表示位置に移した文字行ボックス（実寸mm）。
        const QRectF bounds = entry.boundsMm.translated(entry.item->pos() - object->position());
        if (viewportTransform.mapRect(bounds).adjusted(-3, -3, 3, 3).contains(pixel)) top = entry.item;
    }
    // stroker: 線と輪郭に画面上6pxの選択許容幅を与える。
    QPainterPathStroker stroker;
    stroker.setWidth(12);
    // item: シーンが返した手前から奥への粗い候補。
    for (auto *item : candidates) {
        if (top && item->zValue() <= top->zValue()) break;
        // id: 管理対象なら非空の図形UUID。
        const QUuid id = shapeId(item);
        if (id.isNull() || m_textIds.contains(id) || !m_document.canEditShape(id)) continue;
        // data: 型による塗りつぶしの有無と実寸パスを求める図形。
        const auto data = m_document.shape(id);
        // path: ドラッグプレビューの位置も反映した画面パス（px）。
        const QPainterPath path = viewportTransform.map(m_document.shapePath(*data).translated(item->pos()));
        if ((data->isFilled() && path.contains(pixel)) || stroker.createStroke(path).contains(pixel)) return item;
    }
    return top;
}

/// @copydoc SceneSynchronizer::sync
bool SceneSynchronizer::sync(const QUuid &id)
{
    // data: 検証・追加・表示同期に使う図形データ。
    const auto data = m_document.shape(id);
    if (!data) return false;
    // item: シーンが所有する図形の表示アイテムへの参照。正本データはUUIDでモデルから取得する。
    auto *item = m_entries.value(id).item;
    // added: モデルから初めて表示アイテムを作る必要があるかどうか。
    const bool added = !item;
    // tool: 現在処理するツールの種類。
    DrawingTool tool = DrawingTool::Line;
    switch (data->kind()) {
    case ShapeKind::Line:
        if (!item) item = m_scene.addLine({}, shapePen());
        qgraphicsitem_cast<QGraphicsLineItem*>(item)->setLine(std::get<QLineF>(data->geometryMm));
        break;
    case ShapeKind::Rectangle:
        tool = DrawingTool::Rectangle;
        if (!item) item = m_scene.addRect({}, shapePen(), shapeBrush());
        qgraphicsitem_cast<QGraphicsRectItem*>(item)->setRect(std::get<QRectF>(data->geometryMm));
        break;
    case ShapeKind::Circle: {
        tool = DrawingTool::Circle;
        // circle: 対象の円形状またはその描画アイテム。
        const auto circle = std::get<CircleGeometry>(data->geometryMm);
        // radius: 円の外接矩形の対角へ向かう半径ベクトル（実寸mm）。
        const QPointF radius(circle.radiusMm, circle.radiusMm);
        if (!item) {
            item = new OpenShapeItem<QGraphicsEllipseItem>(); m_scene.addItem(item);
            qgraphicsitem_cast<QGraphicsEllipseItem*>(item)->setPen(shapePen());
            qgraphicsitem_cast<QGraphicsEllipseItem*>(item)->setBrush(shapeBrush());
        }
        qgraphicsitem_cast<QGraphicsEllipseItem*>(item)->setRect(QRectF(circle.centerMm - radius, circle.centerMm + radius));
        static_cast<OpenShapeItem<QGraphicsEllipseItem>*>(item)->setOpenPath(data->localPath(),!data->isFilled());
        break;
    }
    case ShapeKind::Dimension:
    case ShapeKind::Text:
        tool = data->kind() == ShapeKind::Dimension ? DrawingTool::Dimension : DrawingTool::Text;
        if (!item) item = m_scene.addPath({});
        qgraphicsitem_cast<QGraphicsPathItem*>(item)->setPath(m_document.shapePath(*data));
        break;
    case ShapeKind::Polygon:
        tool = DrawingTool::Polygon;
        if (!item) {
            item = new OpenShapeItem<QGraphicsPolygonItem>(); m_scene.addItem(item);
            qgraphicsitem_cast<QGraphicsPolygonItem*>(item)->setPen(shapePen());
            qgraphicsitem_cast<QGraphicsPolygonItem*>(item)->setBrush(shapeBrush());
        }
        qgraphicsitem_cast<QGraphicsPolygonItem*>(item)->setPolygon(std::get<QPolygonF>(data->geometryMm));
        static_cast<OpenShapeItem<QGraphicsPolygonItem>*>(item)->setOpenPath(data->localPath(),!data->isFilled());
        break;
    }
    // owner: 表示と編集可否を決める所属レイヤー。
    const auto owner = m_document.layer(data->layerId);
    // visibility: 縮尺による一時的な非表示を含む実効状態。
    const auto visibility = m_document.effectiveLayerVisibility(data->layerId);
    // pen: グレイ参照では色だけを変え、画面線幅を維持するペン。
    QPen pen = shapePen();
    // brush: 通常の面表示または参照用の薄いグレイ塗り。
    QBrush brush = shapeBrush();
    if (visibility == LayerVisibility::Gray) { pen.setColor(QColor("#999999")); brush = QColor(160,160,160,35); }
    if (data->kind() == ShapeKind::Text || data->kind() == ShapeKind::Dimension) {
        auto *text = qgraphicsitem_cast<QGraphicsPathItem*>(item); // 字形のみ塗る。行ボックスの背景は描かない。
        text->setPen(Qt::NoPen); text->setBrush(pen.color());
    }
    else if (auto *line = qgraphicsitem_cast<QGraphicsLineItem*>(item)) line->setPen(pen);
    else if (auto *rect = qgraphicsitem_cast<QGraphicsRectItem*>(item)) { rect->setPen(pen); rect->setBrush(brush); }
    else if (auto *ellipse = qgraphicsitem_cast<QGraphicsEllipseItem*>(item)) { ellipse->setPen(pen); ellipse->setBrush(brush); }
    else if (auto *polygon = qgraphicsitem_cast<QGraphicsPolygonItem*>(item)) { polygon->setPen(pen); polygon->setBrush(brush); }
    item->setVisible(owner && visibility != LayerVisibility::Hidden);
    item->setFlag(QGraphicsItem::ItemIsSelectable,m_document.canEditShape(data->id));
    item->setTransform(data->rectangleTransform());
    item->setPos(data->positionMm);
    if (added) {
        item->setData(DrawingView::ShapeIdRole, id); item->setData(DrawingView::ShapeToolRole, QVariant::fromValue(tool));
        if (data->kind() == ShapeKind::Text) m_textIds.insert(id);
    }
    m_entries.insert(id, {item, m_document.shapeBounds(*data), visibility,
                         (tool == DrawingTool::Text || tool == DrawingTool::Dimension) && owner ? owner->scaleDenominator : 0});
    return added;
}
