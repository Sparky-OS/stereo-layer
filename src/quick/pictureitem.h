// SPDX-License-Identifier: GPL-2.0-or-later
// SPDX-FileCopyrightText: 2026 Daniel Campos Ramos <Capitain_Jack@yahoo.com>
#pragma once
#include "picture.h"
#include <QQuickItem>
#include <QSize>
#include <QUrl>
#include <QtQml/qqmlregistration.h>
#include <memory>
namespace Stereo
{
class STEREO_LAYER_EXPORT PictureItem : public QQuickItem
{
    Q_OBJECT
    QML_NAMED_ELEMENT(StereoPicture)
    Q_PROPERTY(QUrl source READ source WRITE setSource NOTIFY sourceChanged)
    Q_PROPERTY(bool swapEyes READ swapEyes WRITE setSwapEyes NOTIFY optionsChanged)
    Q_PROPERTY(int inputLayout READ inputLayout WRITE setInputLayout NOTIFY optionsChanged)
    Q_PROPERTY(int inputOrder READ inputOrder WRITE setInputOrder NOTIFY optionsChanged)
    Q_PROPERTY(int anaglyph READ anaglyph WRITE setAnaglyph NOTIFY optionsChanged)
    Q_PROPERTY(int view READ view WRITE setView NOTIFY optionsChanged)
    Q_PROPERTY(qreal zoom READ zoom WRITE setZoom NOTIFY transformChanged)
    Q_PROPERTY(QPointF pan READ pan WRITE setPan NOTIFY transformChanged)
    Q_PROPERTY(bool stereoActive READ stereoActive NOTIFY stereoActiveChanged)
    // Empty, or why the compositor announces stereo and the picture is still shown flat (the declaration of its surface failed)
    Q_PROPERTY(QString stereoFailure READ stereoFailure NOTIFY stereoFailureChanged)
    Q_PROPERTY(bool stereo READ isStereo NOTIFY pictureChanged)
    // The size one view is shown at (Picture::oneViewSize()), or the picture's when it is not a pair
    Q_PROPERTY(QSize pictureSize READ pictureSize NOTIFY pictureChanged)
    Q_PROPERTY(bool approximateColor READ approximateColor NOTIFY pictureChanged)
    Q_PROPERTY(QString colorDisclaimer READ colorDisclaimer CONSTANT)
public:
    explicit PictureItem(QQuickItem *parent = nullptr);
    ~PictureItem() override;
    static bool prepareWindow(QQuickWindow *window);
    // Empty, or why a picture at item's place cannot be a surface of its own and is drawn flat: the item or an ancestor is rotated,
    // scaled or not opaque, or clips it (its clipRect(), in the scene, leaves part of item out by half a device pixel or more). A clip
    // that holds the whole item is no reason. The words name the item's type and objectName, for the log.
    static QString flatReason(const QQuickItem *item);
    QUrl source() const;
    void setSource(const QUrl &source);
    bool swapEyes() const;
    void setSwapEyes(bool swap);
    int inputLayout() const;
    void setInputLayout(int layout);
    int inputOrder() const;
    void setInputOrder(int order);
    int anaglyph() const;
    void setAnaglyph(int pair);
    int view() const;
    void setView(int view);
    qreal zoom() const;
    void setZoom(qreal zoom);
    QPointF pan() const;
    void setPan(const QPointF &pan);
    bool stereoActive() const;
    QString stereoFailure() const;
    // Whether the policy made a pair of the source, on any output; one view's size, or the picture's.
    bool isStereo() const;
    QSize pictureSize() const;
    bool approximateColor() const;
    QString colorDisclaimer() const;
    // Decodes the source again: the person's stored choice for its file changed (FileChoice's changed()), or the file did
    Q_INVOKABLE void refresh();
Q_SIGNALS:
    void sourceChanged();
    void optionsChanged();
    void transformChanged();
    void pictureChanged();
    void stereoActiveChanged();
    void stereoFailureChanged();

protected:
    void updatePolish() override;
    QSGNode *updatePaintNode(QSGNode *node, UpdatePaintNodeData *) override;

private:
    struct Private;
    std::unique_ptr<Private> d;
    void reload();
    void syncWindow(QQuickWindow *window);
};
}
