/**
 * @file drawingdocument.cpp
 * @brief 確定済み図形のID・描画順と、追加・形状更新・移動・削除の変更通知を管理する。
 */

#include "drawingdocument.h"
#include "cadobject.h"
#include "drawingsettings.h"
#include "textobject.h"
#include "dimensionassociation.h"
#include <QScopedValueRollback>
#include <QSet>
#include <QHash>
#include <QUndoStack>
#include <QUndoCommand>
#include <algorithm>
#include <cmath>

namespace {
// kDocumentUndoLimit: 通常の文書履歴が保持する最大操作数。
constexpr int kDocumentUndoLimit = 100;

/// @brief 微小な有効変更を失わないよう、実寸点を成分ごとに厳密比較する。
/// @param a 比較する第1の実寸点（mm）。
/// @param b 比較する第2の実寸点（mm）。
bool samePoint(QPointF a,QPointF b) { return a.x() == b.x() && a.y() == b.y(); }
/// @brief 配置移動量の表現が異なっても、実寸形状・属性が同じかを厳密比較する。
/// @param a 比較元の図形。
/// @param b 比較先の図形。
bool sameShape(const ShapeData &a,const ShapeData &b)
{
    if (a.id != b.id || a.layerId != b.layerId || a.kind() != b.kind() || a.rectangleAngleDeg != b.rectangleAngleDeg
        || (a.kind() == ShapeKind::Polygon && (a.polygonClosed != b.polygonClosed || a.polygonVertexIds != b.polygonVertexIds))) return false;
    if (const auto *line = std::get_if<QLineF>(&a.geometryMm)) {
        // other: 配置を加えて端点比較する第2の線分。
        const auto &other = std::get<QLineF>(b.geometryMm);
        return samePoint(line->p1()+a.positionMm,other.p1()+b.positionMm)
            && samePoint(line->p2()+a.positionMm,other.p2()+b.positionMm);
    }
    if (const auto *rect = std::get_if<QRectF>(&a.geometryMm)) {
        // other: 回転角が同じ矩形の辺長と実寸左下を比較する相手。
        const auto &other = std::get<QRectF>(b.geometryMm);
        return samePoint(rect->topLeft()+a.positionMm,other.topLeft()+b.positionMm)
            && rect->width() == other.width() && rect->height() == other.height();
    }
    if (const auto *circle = std::get_if<CircleGeometry>(&a.geometryMm)) {
        // other: 中心・半径・円弧属性を比較する円。
        const auto &other = std::get<CircleGeometry>(b.geometryMm);
        return samePoint(circle->centerMm+a.positionMm,other.centerMm+b.positionMm)
            && circle->radiusMm == other.radiusMm && circle->startAngleDeg == other.startAngleDeg && circle->sweepAngleDeg == other.sweepAngleDeg;
    }
    if (const auto *text = std::get_if<TextGeometry>(&a.geometryMm)) {
        const auto &other = std::get<TextGeometry>(b.geometryMm); // 比較相手の設定値と字形。
        return text->text == other.text && text->fontFamily == other.fontFamily
            && text->horizontalAlignment == other.horizontalAlignment && text->verticalAlignment == other.verticalAlignment
            && text->pointSizePt == other.pointSizePt && text->unitPath == other.unitPath && text->unitBounds == other.unitBounds
            && samePoint(text->anchorMm+a.positionMm,other.anchorMm+b.positionMm);
    }
    if (const auto *dimension = std::get_if<DimensionGeometry>(&a.geometryMm)) {
        return samePoint(a.positionMm, b.positionMm) && *dimension == std::get<DimensionGeometry>(b.geometryMm);
    }
    // points: 第1のローカル頂点列。other: 同じ順序で比較する第2の頂点列。
    const auto &points = std::get<QPolygonF>(a.geometryMm), &other = std::get<QPolygonF>(b.geometryMm);
    if (points.size() != other.size()) return false;
    // index: 配置込み実寸値を比較する頂点番号。
    for (qsizetype index=0; index<points.size(); ++index)
        if (!samePoint(points[index]+a.positionMm,other[index]+b.positionMm)) return false;
    return true;
}
}

/// @brief 変更された図形だけを保持し、文書へ原子的に復元する履歴コマンド。文書の履歴が所有する。
class DocumentEditCommand : public QUndoCommand {
public:
    /// @brief 検証済みの差分と元の描画位置を保存する。
    /// @param document 復元先の文書。履歴より長く存在する。
    /// @param changes 変更された図形の前後値と描画位置。
    /// @param text 操作の表示名。
    DocumentEditCommand(DrawingDocument *document, std::vector<DrawingDocument::ShapeChange> changes,
                        const QString &text)
        : QUndoCommand(text), m_document(document), m_changes(std::move(changes)),
          m_textScaleFactorsAtCapture(document->m_textScaleFactors)
    {
    }
    /// @brief 変更前の値・UUID・描画順へ戻す。
    void undo() override { apply(false); }
    /// @brief 検証済みの変更後の値・UUID・描画順を再現する。
    void redo() override { apply(true); }
private:
    /// @brief 履歴の図形を複製し、記録後の縮尺操作を文字サイズに反映する。
    /// @param snapshot 履歴が所有する読み取り専用の図形。
    std::unique_ptr<CadObject> restoreObject(const CadObject &snapshot) const
    {
        // restored: 文書が所有できる独立した復元候補。
        auto restored = snapshot.clone();
        // text: 文字の履歴には現在までの縮尺換算を適用する。
        if (auto *text = dynamic_cast<TextObject *>(restored.get())) {
            // current: 現在の累積サイズ換算。captured: 履歴確定時の累積サイズ換算。
            const double current = m_document->m_textScaleFactors.value(snapshot.layerId(), 1);
            const double captured = m_textScaleFactorsAtCapture.value(snapshot.layerId(), 1);
            text->scalePointSize(current / captured);
        }
        return restored;
    }
    /// @brief 全差分を反映してから通知し、受信側へ中間状態を見せない。
    /// @param forward 変更後へ進むならtrue、変更前へ戻すならfalse。
    void apply(bool forward) {
        // pending: 確定前に生成する追加・更新の所有ノード。
        DrawingDocument::ObjectMap pending;
        // removed: この方向で削除されるUUID。
        QSet<QUuid> removed;
        // upserted: 追加・更新をまとめて表示側へ通知するUUID。
        QList<QUuid> upserted;
        // removedIds: 削除をまとめて表示側へ通知するUUID。
        QList<QUuid> removedIds;
        // inserted: この方向で追加される描画位置とUUID。
        std::vector<std::pair<std::size_t, QUuid>> inserted;
        // change: UndoとRedoで対称に扱う前後値。
        for (const auto &change : m_changes) {
            // value: 復元先。source: 復元元の値。
            const auto &value = forward ? change.after : change.before;
            const auto &source = forward ? change.before : change.after;
            if (value) {
                pending.emplace(value->id(), restoreObject(*value));
                upserted.append(value->id());
                if (!source) {
                    inserted.emplace_back(change.index, value->id());
                }
            } else {
                removed.insert(source->id());
                removedIds.append(source->id());
            }
        }

        // order: 追加・削除のときだけ組み立てる描画順。
        std::optional<std::vector<QUuid>> order;
        if (!removed.isEmpty() || !inserted.empty()) {
            order.emplace();
            order->reserve(m_document->m_drawOrder.size() - static_cast<std::size_t>(removed.size())
                           + inserted.size());
            std::sort(inserted.begin(), inserted.end());
            // insertion: 次に元の描画位置へ戻す要素。
            auto insertion = inserted.cbegin();
            // id: 現在の描画順に並ぶ既存図形。
            for (const QUuid &id : m_document->m_drawOrder) {
                if (!removed.contains(id)) {
                    while (insertion != inserted.cend() && insertion->first == order->size()) {
                        order->push_back((insertion++)->second);
                    }
                    order->push_back(id);
                }
            }
            for (; insertion != inserted.cend(); ++insertion) {
                Q_ASSERT(insertion->first == order->size());
                order->push_back(insertion->second);
            }
        }
        // objects: 確定図形の所有先。追加分の容量を通知より前に確保する。
        auto &objects = m_document->m_objects;
        if (!inserted.empty()) {
            objects.reserve(objects.size() + inserted.size());
        }

        emit m_document->aboutToChange();
        // id: 所有先から取り除く図形。
        for (const QUuid &id : removed) {
            objects.erase(id);
        }
        // it: 更新は所有権を差し替え、追加は確保済みのノードを移す。
        for (auto it = pending.begin(); it != pending.end();) {
            // existing: 更新対象の所有ノード。追加時は見つからない。
            const auto existing = objects.find(it->first);
            if (existing == objects.end()) {
                objects.insert(pending.extract(it++));
            } else {
                existing->second = std::move(it++->second);
            }
        }
        if (order) {
            m_document->m_drawOrder.swap(*order);
        }
        emit m_document->shapesCommitted(upserted, removedIds);
        // change: モデル全体の確定後に種類別通知を出す差分。
        for (const auto &change : m_changes) {
            // value: 復元後の値。source: 復元前の値。
            const auto &value = forward ? change.after : change.before, &source = forward ? change.before : change.after;
            if (!value) emit m_document->shapeRemoved(source->id());
            else if (!source) emit m_document->shapeAdded(value->id());
            else emit m_document->shapeChanged(value->id());
        }
    }
    // m_document: このコマンドを所有する文書。コマンド破棄後まで生存する。
    DrawingDocument *m_document;
    // m_changes: 変更図形だけの前後値と描画位置。
    std::vector<DrawingDocument::ShapeChange> m_changes;
    // m_textScaleFactorsAtCapture: 履歴確定時のレイヤー別累積サイズ換算。縮尺操作自体は履歴に追加しない。
    QHash<QUuid,double> m_textScaleFactorsAtCapture;
};

/// @brief レイヤーの追加・名前変更を共通の文書履歴へ記録する。履歴スタックが所有する。
class LayerEditCommand : public QUndoCommand {
public:
    /// @brief 対象レイヤーの前後値と、新規追加前のアクティブUUIDを保持する。
    /// @param document コマンドを所有する文書。
    /// @param before 変更前の値。空の場合はレイヤー追加。
    /// @param after 追加・変更後の値。
    LayerEditCommand(DrawingDocument *document,std::optional<DrawingLayer> before,DrawingLayer after)
        : QUndoCommand(before ? QObject::tr("レイヤーを変更") : QObject::tr("レイヤーを追加")),
          m_document(document),m_before(before),m_after(after),m_previousActive(document->activeLayerId()) {}
    /// @brief 変更前の名前へ戻す。追加を取り消す場合は元のアクティブレイヤーへ戻す。
    void undo() override {
        emit m_document->aboutToChange();
        if (m_before) replace(*m_before);
        else {
            // 履歴外で変更した縮尺なども、レイヤー自体を復元するときには失わない。
            if (const auto current = m_document->layer(m_after.id)) m_after = *current;
            m_document->m_layers.erase(std::remove_if(m_document->m_layers.begin(),m_document->m_layers.end(),
                // data: 追加を取り消す対象のレイヤー。
                [this](const DrawingLayer &data) { return data.id == m_after.id; }),m_document->m_layers.end());
            if (m_document->m_activeLayerId == m_after.id)
                m_document->m_activeLayerId = m_document->layer(m_previousActive) ? m_previousActive : m_document->m_layers.first().id;
        }
        emit m_document->layersChanged();
    }
    /// @brief 属性を再適用し、追加時は新しいレイヤーをアクティブにする。
    void redo() override {
        emit m_document->aboutToChange();
        if (m_before) replace(m_after);
        else { m_after.visibility = LayerVisibility::Visible; m_document->m_layers.append(m_after); m_document->m_activeLayerId = m_after.id; }
        emit m_document->layersChanged();
    }
private:
    /// @brief UUID・順番・表示状態を保ち、対象の名前だけを置き換える。
    /// @param value 復元する名前を持つレイヤー値。
    void replace(const DrawingLayer &value) {
        // data: 同じUUIDを持つレイヤー。
        for (auto &data : m_document->m_layers) if (data.id == value.id) { data.name = value.name; break; }
    }
    // m_document: 履歴を所有し、このコマンドより長く存在する文書。
    DrawingDocument *m_document;
    // m_before: 編集前のレイヤー。追加の場合は空。
    std::optional<DrawingLayer> m_before;
    // m_after: 追加・編集後のレイヤー属性。
    DrawingLayer m_after;
    // m_previousActive: 追加取り消し時の復帰先UUID。
    QUuid m_previousActive;
};

/// @brief 指定UUIDのレイヤーをコピーで返す。
/// @param id 検索するUUID。
std::optional<DrawingLayer> DrawingDocument::layer(const QUuid &id) const {
    // data: 文書が保持する各レイヤー。
    for (const auto &data : m_layers) if (data.id == id) return data;
    return std::nullopt;
}
/// @brief 名前を大文字小文字を区別せず重複検証し、制御文字を拒否する。
/// @param name 検証する名前。
/// @param except 名前変更対象として除外するUUID。
bool DrawingDocument::validLayerName(const QString &name,const QUuid &except) const {
    if (name.isEmpty()) return false;
    // character: 改行等を名前へ混入させないために確認する文字。
    for (const auto character : name) if (character.category() == QChar::Other_Control) return false;
    // data: 名前の重複を調べる既存レイヤー。
    for (const auto &data : m_layers) if (data.id != except && data.name.compare(name,Qt::CaseInsensitive) == 0) return false;
    return true;
}
/// @brief 自動採番または明示名を検証し、作成を1件の履歴として登録する。
/// @param name 空なら自動採番、それ以外は明示的な名前。
QUuid DrawingDocument::addLayer(const QString &name) {
    if (m_mutating) return {};
    // nextName: 前後の空白を除去した候補名。
    QString nextName = name.trimmed();
    if (name.isEmpty()) {
        // number: 未使用のデフォルト名を探す連番。
        int number=1; do { nextName = tr("レイヤー%1").arg(number++); } while (!validLayerName(nextName));
    }
    if (!validLayerName(nextName)) return {};
    // next: 新しく発行した安定UUIDを持つレイヤー。
    const DrawingLayer next{QUuid::createUuid(),nextName,LayerVisibility::Visible};
    // guard: 履歴登録中の再入を防止する。
    QScopedValueRollback<bool> guard(m_mutating,true); m_history->push(new LayerEditCommand(this,std::nullopt,next)); return next.id;
}
/// @brief 同じレイヤーUUIDを保持して名前だけを履歴へ記録する。
/// @param id 対象レイヤーUUID。
/// @param name 指定された新しい名前。
bool DrawingDocument::renameLayer(const QUuid &id,const QString &name) {
    // before: 変更前の値のコピー。
    const auto before = layer(id);
    // nextName: 前後の空白を除去した名前。
    const QString nextName = name.trimmed();
    if (m_mutating || !before || !validLayerName(nextName,id)) return false;
    if (before->name == nextName) return true;
    // next: 変更する名前以外を維持した候補。
    auto next = *before; next.name = nextName;
    // guard: 履歴登録中の再入を防ぐ。
    QScopedValueRollback<bool> guard(m_mutating,true); m_history->push(new LayerEditCommand(this,before,next)); return true;
}

/// @brief 新規作成を許可する通常表示のアクティブレイヤーがあるかを返す。
bool DrawingDocument::canCreateShape() const {
    // active: 現在の新規図形の所属先。
    const auto active = layer(m_activeLayerId); return active && active->visibility == LayerVisibility::Visible;
}
/// @brief 通常表示のレイヤーに所属する図形だけ編集を許可する。
/// @param id 対象図形UUID。
bool DrawingDocument::canEditShape(const QUuid &id) const {
    // object: 編集対象の読み取り専用参照。
    const auto *object = findObject(id);
    return object && effectiveLayerVisibility(object->layerId()) == LayerVisibility::Visible;
}
/// @brief レイヤーをアクティブにし、非表示・グレイなら通常表示へ戻す。
/// @param id 対象レイヤーUUID。存在しなければ変更しない。
bool DrawingDocument::setActiveLayer(const QUuid &id) {
    // target: 切り替え先のレイヤーのコピー。
    const auto target = layer(id);
    if (m_mutating || !target) return false;
    if (m_activeLayerId == id && target->visibility == LayerVisibility::Visible) return true;
    // guard: 表示状態の通知中に別の文書操作を割り込ませない。
    QScopedValueRollback<bool> guard(m_mutating,true); emit aboutToChange();
    m_activeLayerId = target->id;
    // data: 新しいアクティブを必ず通常表示にする対象。
    for (auto &data : m_layers) if (data.id == target->id) data.visibility = LayerVisibility::Visible;
    emit layersChanged(); return true;
}
/// @brief 表示設定だけを変更し、履歴を追加したりRedoを破棄したりしない。
/// @param id 対象レイヤーUUID。
/// @param visibility 通常・非表示・グレイの指定。
bool DrawingDocument::setLayerVisibility(const QUuid &id,LayerVisibility visibility) {
    // target: 存在・無変更を確認する対象のコピー。
    const auto target = layer(id);
    if (m_mutating || !target || (visibility != LayerVisibility::Visible && visibility != LayerVisibility::Hidden && visibility != LayerVisibility::Gray)) return false;
    if (target->visibility == visibility) return true;
    // guard: 状態変更と通知を一貫した1回の操作にする。
    QScopedValueRollback<bool> guard(m_mutating,true); emit aboutToChange();
    // data: 表示状態だけを変更する対象。
    for (auto &data : m_layers) if (data.id == target->id) data.visibility = visibility;
    emit layersChanged(); return true;
}

/// @brief 他のレイヤーや図形寸法を変えずに縮尺を確定する。表示操作なのでRedoを保持する。
/// @param id 変更対象レイヤーのUUID。
/// @param denominator 新しい縮尺1:Nの分母。
/// @param scaleText trueなら文字の設定pt自体を旧分母／新分母の比で変更する。
bool DrawingDocument::setLayerScale(const QUuid &id,double denominator,bool scaleText) {
    // target: 存在・変更前の縮尺を確認する値コピー。
    const auto target = layer(id);
    if (m_mutating || !target || !DrawingSettings::isValidScale(denominator)) return false;
    if (target->scaleDenominator == denominator) return true;
    const double ratio=scaleText ? target->scaleDenominator/denominator : 1; // 用紙上のサイズを縮尺比で換算する倍率。
    const double cumulative=m_textScaleFactors.value(id,1)*ratio; // Undo／Redoで維持する累積の設定pt換算。
    if (!std::isfinite(cumulative) || cumulative<=0) return false;
    // replacements: 置換が必要な検証済みの文字だけを保持する。
    std::vector<std::unique_ptr<CadObject>> replacements;
    // changed: サイズ変更を通知する文字UUID。
    QList<QUuid> changed;
    // objectId: 通知順を維持するため描画順に調べる図形のUUID。
    for (const QUuid &objectId : m_drawOrder) {
        // object: 現在の文字候補。図形の正本は確定まで更新しない。
        const auto *object = findObject(objectId);
        if (object->layerId() != id || (object->kind() != ShapeKind::Text && object->kind() != ShapeKind::Dimension)) {
            continue;
        }
        // candidate: 字形キャッシュを維持したまま縮尺を検証する独立複製。
        auto candidate = object->clone();
        if (candidate->kind() == ShapeKind::Text) static_cast<TextObject &>(*candidate).scalePointSize(ratio);
        if (!candidate->isValid(denominator)) {
            return false;
        }
        if (scaleText && candidate->kind() == ShapeKind::Text) {
            changed.append(object->id());
            replacements.push_back(std::move(candidate));
        }
    }
    // guard: 縮尺と全候補の確定の間に編集を再入させない。
    QScopedValueRollback<bool> guard(m_mutating, true);
    emit aboutToChange();
    // candidate: 検証済みの文字。所属と描画順を維持して置き換える。
    for (auto &candidate : replacements) {
        m_objects.at(candidate->id()) = std::move(candidate);
    }
    m_textScaleFactors.insert(id, cumulative);
    for (auto &data : m_layers) if (data.id == id) data.scaleDenominator=denominator; // 対象レイヤーの縮尺だけを更新する。
    if (!changed.isEmpty()) emit shapesCommitted(changed, {});
    emit layersChanged();
    for (const auto &changedId : changed) emit shapeChanged(changedId); // 情報パレットにも新しいpt値を反映する。
    return true;
}
/// @brief 実際の設定ptとレイヤー縮尺から描画パスを得る。
/// @param data 文書内の図形。
QPainterPath DrawingDocument::shapePath(const ShapeData &data) const {
    const auto owner=layer(data.layerId); // 紙面mmから実寸への換算元。
    return data.localPath(owner ? owner->scaleDenominator : 1);
}
/// @brief 文字の空白を含む行ボックスも実寸で返す。
/// @param data 文書内の図形。
QRectF DrawingDocument::shapeBounds(const ShapeData &data) const {
    const auto owner=layer(data.layerId); // 紙面mmから実寸への換算元。
    return data.boundsMm(owner ? owner->scaleDenominator : 1);
}
/// @copydoc DrawingDocument::shapeBounds(const CadObject &) const
QRectF DrawingDocument::shapeBounds(const CadObject &object) const
{
    // owner: 文字の紙面寸法の換算に使う所属レイヤー。
    const auto owner = layer(object.layerId());
    return object.boundingRect(owner ? owner->scaleDenominator : 1);
}
/// @brief 表示倍率込みの範囲を検証する。モデル検証でフォントAPIは使用しない。
/// @param data 確定候補。
bool DrawingDocument::validShape(const ShapeData &data) const {
    const auto owner=layer(data.layerId); // 対象の所属先。
    return owner && data.isValid(owner->scaleDenominator);
}
/// @brief 縮尺が一致する場合だけ手動の表示状態を使い、不一致の場合は一時的に隠す。
/// @param id 表示状態を調べるレイヤーUUID。
LayerVisibility DrawingDocument::effectiveLayerVisibility(const QUuid &id) const {
    // target: 表示対象レイヤー。active: 表示換算の基準となるレイヤー。
    const auto target = layer(id), active = layer(m_activeLayerId);
    if (!target || !active || target->scaleDenominator != active->scaleDenominator) return LayerVisibility::Hidden;
    return target->visibility;
}

/// @brief 文書内で共通に使うQt標準の履歴スタックを作る。
/// @param parent 文書を所有するQtの親。
DrawingDocument::DrawingDocument(QObject *parent) : QObject(parent),m_history(new QUndoStack(this))
{
    m_layers.append({QUuid::createUuid(),tr("レイヤー1"),LayerVisibility::Visible}); m_activeLayerId = m_layers.first().id;
    m_history->setUndoLimit(kDocumentUndoLimit);
    connect(m_history,&QUndoStack::indexChanged,this,&DrawingDocument::historyChanged);
}
/// @brief コマンドが文書メンバーより先に破棄されるようにする。
DrawingDocument::~DrawingDocument() { disconnect(m_history,nullptr,this,nullptr); delete m_history; }
/// @brief 戻せる確定操作があるかどうかを返す。
bool DrawingDocument::canUndo() const { return m_history->canUndo(); }
/// @brief やり直せる確定操作があるかどうかを返す。
bool DrawingDocument::canRedo() const { return m_history->canRedo(); }
/// @brief 通知中の入れ子Undoを拒否して1操作だけ復元する。
bool DrawingDocument::undo() {
    if (m_mutating || !canUndo()) return false;
    // guard: 復元通知中に別の変更・Undoを割り込ませないガード。
    QScopedValueRollback<bool> guard(m_mutating,true);
    emit historyAboutToRestore(); m_history->undo(); return true;
}
/// @brief 通知中の入れ子Redoを拒否して1操作だけ復元する。
bool DrawingDocument::redo() {
    if (m_mutating || !canRedo()) return false;
    // guard: 復元通知中に別の変更・Redoを割り込ませないガード。
    QScopedValueRollback<bool> guard(m_mutating,true);
    emit historyAboutToRestore(); m_history->redo(); return true;
}
/// @copydoc DrawingDocument::commit
bool DrawingDocument::appendDimensionChanges(std::vector<ShapeChange> &changes) const
{
    if (changes.empty()) return true;
    // changed: この操作に含まれる図形の最終候補をUUIDで参照する。
    QHash<QUuid, std::size_t> changed;
    for (std::size_t index = 0; index < changes.size(); ++index) {
        const auto &change = changes[index]; // 操作対象の前後状態。
        changed.insert(change.before ? change.before->id() : change.after->id(), index);
    }
    // id: 描画順の既存図形。寸法への関連更新を同じ操作にまとめる。
    for (const QUuid &id : m_drawOrder) {
        const auto *original = findObject(id); // 現在の確定状態。
        if (original->kind() != ShapeKind::Dimension) continue;
        const auto index = changed.constFind(id); // 直接編集もされる場合の候補位置。
        const auto *target = index == changed.cend() ? original : changes[*index].after.get();
        if (!target) continue;
        auto data = target->snapshot(); // 独立した連動更新候補。
        auto &dimension = std::get<DimensionGeometry>(data.geometryMm); // 候補内の共有点列。
        bool updated = false; // 追従または連動解除が生じたか。
        const bool layerChanged = target->layerId() != original->layerId();
        for (auto &point : dimension.points) {
            if (!point.reference) continue;
            const auto linked = changed.constFind(point.reference->shapeId); // 参照先の操作後の状態。
            if (linked == changed.cend() && !layerChanged) continue;
            const auto *source = linked == changed.cend() ? findObject(point.reference->shapeId)
                : changes[*linked].after.get(); // 削除なら空。
            const auto position = source && source->layerId() == data.layerId
                ? resolveDimensionReference(source->snapshot(), *point.reference) : std::nullopt;
            if (position) point.positionMm = *position - data.positionMm;
            else point.reference.reset();
            updated = true;
        }
        if (!updated) continue;
        updateDimensionExtensionSigns(dimension);
        if (!validShape(data)) return false;
        if (index == changed.cend()) changes.push_back({original->clone(), makeCadObject(data)});
        else changes[*index].after = makeCadObject(data);
    }
    return true;
}

bool DrawingDocument::commit(std::vector<ShapeChange> changes, const QString &text)
{
    if (m_mutating) return false;
    if (changes.empty()) return true;
    if (!appendDimensionChanges(changes)) return false;
    // command: 履歴へ所有権を移す差分コマンド。
    auto command = std::make_unique<DocumentEditCommand>(this, std::move(changes), text);
    // guard: push時のredoと各通知を含めて再入を拒否する。
    QScopedValueRollback<bool> guard(m_mutating, true);
    m_history->push(command.release());
    return true;
}

/// @copydoc DrawingDocument::validateNewDimensionReferences
void DrawingDocument::validateNewDimensionReferences(DimensionGeometry &geometry) const
{
    for (auto &point : geometry.points) {
        if (!point.reference) continue;
        const auto *target = findObject(point.reference->shapeId);
        const auto location = target && target->layerId() == m_activeLayerId
            ? resolveDimensionReference(target->snapshot(), *point.reference) : std::nullopt;
        if (!location || !samePoint(*location, point.positionMm)) point.reference.reset();
    }
}

/// @copydoc DrawingDocument::shapes
QList<ShapeData> DrawingDocument::shapes() const
{
    // result: UIや候補生成用の、描画順を保った一時的な値。
    QList<ShapeData> result;
    result.reserve(static_cast<qsizetype>(m_objects.size()));
    // id: 描画順で値を取得する確定図形のUUID。
    for (const QUuid &id : m_drawOrder) {
        result.append(m_objects.at(id)->snapshot());
    }
    return result;
}

/// @copydoc DrawingDocument::findObject
const CadObject *DrawingDocument::findObject(const QUuid &id) const
{
    // it: 一致する図形の所有ノード。
    const auto it = m_objects.find(id);
    return it == m_objects.end() ? nullptr : it->second.get();
}

/// @copydoc DrawingDocument::shape
std::optional<ShapeData> DrawingDocument::shape(const QUuid &id) const
{
    // object: 値を取得する間だけ参照する確定図形。
    const auto *object = findObject(id);
    return object ? std::optional<ShapeData>(object->snapshot()) : std::nullopt;
}

/// @brief 有効な形状へ新しいUUIDを付けて追加する。不正値や再入時は空のUUIDを返す。
/// @param geometryMm 配置前の形状データ（実寸mm）。
QUuid DrawingDocument::addShape(ShapeGeometry geometryMm)
{
    if (m_mutating || !canCreateShape()) return {};
    // data: 検証・追加・表示同期に使う図形データ。
    ShapeData data{QUuid::createUuid(), std::move(geometryMm), {}}; data.layerId = m_activeLayerId;
    if (const auto *polygon = std::get_if<QPolygonF>(&data.geometryMm)) {
        for (qsizetype index = 0; index < polygon->size(); ++index) data.polygonVertexIds.append(QUuid::createUuid());
    }
    if (auto *dimension = std::get_if<DimensionGeometry>(&data.geometryMm)) {
        // points: 新規寸法で区間の退化や逆行を検証する点列。
        std::vector<QPointF> points;
        for (const auto &point : dimension->points) points.push_back(point.positionMm);
        if (!canCreateDimension(dimension->axis, points)) return {};
        validateNewDimensionReferences(*dimension);
        updateDimensionExtensionSigns(*dimension);
    }
    if (findObject(data.id) || !validShape(data)) return {};
    // changes: 新規図形の独立状態と末尾の描画位置。
    std::vector<ShapeChange> changes;
    changes.push_back({nullptr, makeCadObject(data), m_drawOrder.size()});
    if (!commit(std::move(changes), tr("図形を作成"))) return {};
    return data.id;
}

/// @copydoc DrawingDocument::addDimensionChain
QUuid DrawingDocument::addDimensionChain(const DimensionGeometry &geometry)
{
    if (m_mutating || !canCreateShape() || geometry.points.size() < 2
        || geometry.segmentIds.size() != geometry.points.size() - 1) return {};
    // points: すべての区間の投影距離と入力方向を先に検証する点列。
    std::vector<QPointF> points;
    for (const auto &point : geometry.points) points.push_back(point.positionMm);
    if (!canCreateDimension(geometry.axis, points)) return {};
    // id: すべての履歴段階に共通の寸法UUID。
    const QUuid id = QUuid::createUuid();
    if (findObject(id)) return {};
    // placement: 全段階で維持する絶対配置（実寸mm）。
    const double placement = dimensionLinePosition(geometry.axis, points.front(), points.back(), geometry.offsetMm);
    // commands: 全区間を検証するまで履歴には登録しないコマンド。
    std::vector<std::unique_ptr<DocumentEditCommand>> commands;
    // before: 直前の履歴段階の独立した図形状態。
    std::unique_ptr<CadObject> before;
    // count: 初区間から順に増やす測定点数。
    for (std::size_t count = 2; count <= points.size(); ++count) {
        // prefix: 同じ絶対位置に配置する、この履歴段階の点と区間。
        auto prefix = geometry;
        prefix.chain = true;
        prefix.points.resize(count);
        prefix.segmentIds.resize(count - 1);
        prefix.offsetMm = placement - dimensionLinePosition(geometry.axis, points.front(), points[count - 1], 0);
        validateNewDimensionReferences(prefix);
        updateDimensionExtensionSigns(prefix);
        // data: 確定前の縮尺・座標検証に渡す値。
        ShapeData data{id, std::move(prefix), {}};
        data.layerId = m_activeLayerId;
        if (!validShape(data)) return {};
        // after: この段階の図形状態。次段階にも独立複製を作る。
        auto after = makeCadObject(data);
        // changes: 初区間は追加、その後は同一UUIDの更新。
        std::vector<ShapeChange> changes;
        changes.push_back({std::move(before), after->clone(), m_drawOrder.size()});
        before = std::move(after);
        commands.push_back(std::make_unique<DocumentEditCommand>(this, std::move(changes), tr("直列寸法の区間を追加")));
    }
    // guard: すべての確定区間を登録する間、通知中の編集を拒否する。
    QScopedValueRollback<bool> guard(m_mutating, true);
    // command: 検証済みの履歴を順に適用する。
    for (auto &command : commands) m_history->push(command.release());
    return id;
}

/// @copydoc DrawingDocument::prepareTranslation
bool DrawingDocument::prepareTranslation(const QList<QUuid> &ids, QPointF delta,
                                         std::vector<ShapeChange> *changes) const
{
    if (ids.isEmpty() || !std::isfinite(delta.x()) || !std::isfinite(delta.y())) {
        return false;
    }
    // seen: 同じUUIDへの二重移動を避ける対象集合。
    QSet<QUuid> seen;
    // id: 移動対象図形の識別子。
    for (const QUuid &id : ids) {
        if (seen.contains(id)) {
            continue;
        }
        seen.insert(id);
        // object: 移動元の確定図形。編集可否を所属レイヤーで判定する。
        const auto *object = findObject(id);
        if (!object) {
            return false;
        }
        // owner: 検証時に使う所属レイヤーと縮尺。
        const auto owner = layer(object->layerId());
        if (!owner || effectiveLayerVisibility(owner->id) != LayerVisibility::Visible) {
            return false;
        }
        // candidate: 確定図形を変更せずに移動を検証する独立複製。
        auto candidate = object->clone();
        if (candidate->kind() == ShapeKind::Dimension) {
            auto data = candidate->snapshot(); // 寸法固有の配置候補。
            auto &dimension = std::get<DimensionGeometry>(data.geometryMm);
            const bool linked = std::any_of(dimension.points.begin(), dimension.points.end(),
                [](const auto &point) { return point.reference.has_value(); });
            if (!linked) {
                candidate->translate(delta);
            } else {
                const bool related = std::any_of(dimension.points.begin(), dimension.points.end(),
                    [&ids](const auto &point) { return point.reference && ids.contains(point.reference->shapeId); });
                if (related) {
                    for (auto &point : dimension.points) if (!point.reference) point.positionMm += delta;
                } else {
                    dimension.offsetMm += dimension.axis == DimensionAxis::Horizontal ? delta.y() : delta.x();
                }
                updateDimensionExtensionSigns(dimension);
                candidate = makeCadObject(data);
            }
        } else candidate->translate(delta);
        if (!candidate->isValid(owner->scaleDenominator)) {
            return false;
        }
        if (changes && !sameShape(object->snapshot(), candidate->snapshot())) {
            changes->push_back({object->clone(), std::move(candidate)});
        }
    }
    return true;
}

/// @copydoc DrawingDocument::canTranslateShapes
bool DrawingDocument::canTranslateShapes(const QList<QUuid> &ids, QPointF delta) const
{
    return prepareTranslation(ids, delta, nullptr);
}

/// @copydoc DrawingDocument::translationPreview
std::optional<QList<ShapeData>> DrawingDocument::translationPreview(const QList<QUuid> &ids, QPointF deltaMm) const
{
    std::vector<ShapeChange> changes;
    if (!prepareTranslation(ids, deltaMm, &changes) || !appendDimensionChanges(changes)) return std::nullopt;
    QList<ShapeData> result;
    for (const auto &change : changes) result.append(change.after->snapshot());
    return result;
}

/// @copydoc DrawingDocument::moveShapesToLayer
bool DrawingDocument::moveShapesToLayer(const QList<QUuid> &ids, const QUuid &target)
{
    if (m_mutating || ids.isEmpty() || !layer(target)) return false;
    std::vector<ShapeChange> changes;
    QSet<QUuid> visited;
    for (const auto &id : ids) {
        if (visited.contains(id)) continue;
        visited.insert(id);
        auto data = shape(id);
        if (!data || !canEditShape(id)) return false;
        if (data->layerId == target) continue;
        data->layerId = target;
        if (!validShape(*data)) return false;
        changes.push_back({findObject(id)->clone(), makeCadObject(*data)});
    }
    return commit(std::move(changes), tr("図形のレイヤーを移動"));
}

/// @copydoc DrawingDocument::translateShapes
bool DrawingDocument::translateShapes(const QList<QUuid> &ids, QPointF delta)
{
    if (m_mutating) {
        return false;
    }
    // changes: 確定可能な移動差分。不正な対象があれば全件中止する。
    std::vector<ShapeChange> changes;
    return prepareTranslation(ids, delta, &changes) && commit(std::move(changes), tr("図形を移動"));
}

/// @brief 存在を全件確認して図形を削除する。重複IDは1回だけ処理する。
/// @param ids 操作対象の図形UUID一覧。重複は一括操作でまとめて扱う。
bool DrawingDocument::removeShapes(const QList<QUuid> &ids)
{
    if (m_mutating || ids.isEmpty()) return false;
    // id: 図形インスタンスを識別するUUID。CSVの機能IDとは別に扱う。
    for (const auto &id : ids) if (!canEditShape(id)) return false;
    // unique: 重複を取り除いた対象UUIDの集合。
    const QSet<QUuid> unique(ids.cbegin(), ids.cend());
    // changes: 元の描画位置を含む削除差分。
    std::vector<ShapeChange> changes;
    // index: Undoで再挿入する元の描画位置。
    for (std::size_t index = 0; index < m_drawOrder.size(); ++index) {
        // id: 現在の図形UUID。
        const QUuid &id = m_drawOrder[index];
        if (unique.contains(id)) {
            changes.push_back({m_objects.at(id)->clone(), nullptr, index});
        }
    }
    return commit(std::move(changes), tr("図形を削除"));
}

/// @brief 実寸の端点を検証して直線を更新する。座標やサイズが不正な場合は形状を維持する。
/// @param id 変更する直線のUUID。
/// @param lineMm 配置移動量を反映済みの始点・終点（実寸mm）。
bool DrawingDocument::setLineEndpoints(const QUuid &id, const QLineF &lineMm)
{
    if (m_mutating) return false;
    // original: 現在の確定データのコピー。種類と変更前の実寸形状を確認する。
    const auto original = shape(id);
    if (!original || !canEditShape(id) || original->kind() != ShapeKind::Line) return false;
    // next: 実寸座標に統合した候補形状。配置を0にし、ローカル座標の範囲制限にも合わせる。
    ShapeData next = *original; next.geometryMm = lineMm; next.positionMm = {};
    return updateShape(next);
}

/// @brief 幅・高さが正の実寸矩形を検証して置き換える。無変更・不正値では通知しない。
/// @param id 変更する四角形UUID。
/// @param boundsMm 呼び出し側が基準位置を計算済みの矩形（実寸mm）。
bool DrawingDocument::setRectangleBounds(const QUuid &id, const QRectF &boundsMm)
{
    if (m_mutating) return false;
    // original: 種類と現在の配置を確認する、変更前の図形データのコピー。
    const auto original = shape(id);
    if (!original || !canEditShape(id) || original->kind() != ShapeKind::Rectangle) return false;
    // next: 配置を実寸形状へ統合して検証する候補。通知中もUUIDを固定して保持する。
    ShapeData next = *original; next.geometryMm = boundsMm; next.positionMm = {};
    return updateShape(next);
}

/// @brief 中心の実寸座標を変えずに、有限の正半径で円を更新する。
/// @param id 対象の円UUID。
/// @param radiusMm 新しい半径（実寸mm）。外接範囲が描画可能な座標内にあることも検証する。
bool DrawingDocument::setCircleRadius(const QUuid &id, double radiusMm)
{
    if (m_mutating) return false;
    // original: 種類・中心・現在の半径を確認する、変更前の図形データのコピー。
    const auto original = shape(id);
    if (!original || !canEditShape(id) || original->kind() != ShapeKind::Circle) return false;
    // circle: 現在のローカル中心・半径。配置移動量は中心へ加えて正本を更新する。
    const auto circle = std::get<CircleGeometry>(original->geometryMm);
    // next: 中心の実寸座標を保持した候補。配置移動量は0へ統合する。
    ShapeData next = *original;
    next.positionMm = {}; next.geometryMm = CircleGeometry{circle.centerMm + original->positionMm, radiusMm,
                                                          circle.startAngleDeg,circle.sweepAngleDeg};
    return updateShape(next);
}

/// @copydoc DrawingDocument::editDimensions
bool DrawingDocument::editDimensions(const QList<QUuid> &ids, const std::function<void(DimensionGeometry &)> &edit)
{
    if (m_mutating || ids.isEmpty()) return false;
    std::vector<ShapeChange> changes;
    {
        // guard: 候補の編集時に文書へ再入することを禁止する。
        QScopedValueRollback<bool> guard(m_mutating, true);
        QSet<QUuid> visited;
        for (const auto &id : ids) {
            if (visited.contains(id)) continue;
            visited.insert(id);
            auto next = shape(id);
            if (!next || next->kind() != ShapeKind::Dimension || !canEditShape(id)) return false;
            auto &geometry = std::get<DimensionGeometry>(next->geometryMm);
            const auto before = geometry;
            edit(geometry);
            if (geometry.points.size() != before.points.size() || geometry.segmentIds != before.segmentIds
                || geometry.axis != before.axis || geometry.chain != before.chain) return false;
            for (std::size_t index = 0; index < before.points.size(); ++index) {
                const auto &original = before.points[index];
                const auto &point = geometry.points[index];
                if (point.id != original.id || (point.reference && !(point.reference == original.reference))
                    || (original.reference && point.positionMm != original.positionMm)) return false;
            }
            updateDimensionExtensionSigns(geometry);
            if (!validShape(*next)) return false;
            if (geometry == before) continue;
            changes.push_back({m_objects.at(id)->clone(), makeCadObject(*next)});
        }
    }
    return changes.empty() || commit(std::move(changes), tr("寸法を編集"));
}

/// @brief 全属性を検証して更新し、通知中は候補値をコピーで保持して再入を拒否する。
/// @param candidate 同じUUID・種類で更新する候補形状。座標は実寸mm。
bool DrawingDocument::updateShape(const ShapeData &candidate)
{
    // next: 通知コールバックから独立させた更新候補。
    ShapeData next = candidate;
    if (const auto *polygon = std::get_if<QPolygonF>(&next.geometryMm);
        polygon && polygon->size() != next.polygonVertexIds.size()) {
        // 頂点の対応を明示しない差し替えは、別頂点への誤連動を防ぐため新しいIDを付ける。
        next.polygonVertexIds.clear();
        for (qsizetype index = 0; index < polygon->size(); ++index) next.polygonVertexIds.append(QUuid::createUuid());
    }
    // original: 同じ図形種類とUUIDを確認する変更前の値。
    const auto original = shape(next.id);
    if (m_mutating || !original || !canEditShape(next.id) || next.layerId != original->layerId || original->kind() != next.kind() || !validShape(next) || !layer(next.layerId)) return false;
    if (next.kind() == ShapeKind::Dimension) return false;
    if (sameShape(*original, next)) {
        return true;
    }
    // changes: 変更前と検証済みの変更後をそれぞれ独立して保持する。
    std::vector<ShapeChange> changes;
    changes.push_back({m_objects.at(next.id)->clone(), makeCadObject(next)});
    return commit(std::move(changes), tr("図形を編集"));
}
