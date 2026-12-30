/**
 * @file dimensionpanel.h
 * @brief 寸法の表示設定と測定点を編集する情報パレット。
 */
#ifndef DIMENSIONPANEL_H
#define DIMENSIONPANEL_H

#include "dimensiongeometry.h"
#include <QGroupBox>
#include <QPointer>
#include <functional>

class DrawingDocument;
class ShapeSelectionModel;
class QFormLayout;
class QLabel;
class QComboBox;

/// @brief 寸法だけの選択に対し、変更した項目を個別に文書へ渡す。
class DimensionPanel : public QGroupBox
{
    Q_OBJECT
public:
    DimensionPanel(DrawingDocument *document, ShapeSelectionModel *selection, QWidget *parent);
signals:
    /// @brief 情報パレット内で編集中の測定点と区間を図面に表示する。
    void detailHighlighted(QPointF point, QLineF interval, bool visible);
private:
    using Read = std::function<QVariant(const DimensionGeometry &)>;
    using Write = std::function<void(DimensionGeometry &, const QVariant &)>;
    void addField(const QString &title, Read read, Write write, const QStringList &choices = {},
                  bool numeric = false, bool single = false, bool optional = false);
    void refresh();
    QList<DimensionGeometry> dimensions() const;
    void edit(const std::function<void(DimensionGeometry &)> &write);
    void move(QPointF delta);
    QPointer<DrawingDocument> m_document; // 文書は所有しない。
    QPointer<ShapeSelectionModel> m_selection; // 選択モデルは所有しない。
    QFormLayout *m_form; // 寸法情報の全項目を配置する。
    QLabel *m_summary; // 単一寸法または選択区間の状態。
    QLabel *m_error; // 編集がモデルで拒否された場合に表示する。
    QComboBox *m_point; // 共有測定点の選択。
    QComboBox *m_interval; // 共通設定または区間の選択。
    QList<std::function<void(const QList<DimensionGeometry> &)>> m_refreshFields;
    QUuid m_currentId; // 点・区間インデックスが属する単独選択。
};

#endif
