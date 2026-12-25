#pragma once
// Stands in for QQuickFramebufferObject: a Qt Quick item drawn by OpenGL ES
// through ANGLE into pictures that Qt, drawing with Metal, shows as they are.
#include <QQuickItem>

#include "angle.h"

class AngleItem : public QQuickItem {
    Q_OBJECT

public:
    // Lives on the thread that draws, with its context current in every call.
    class Renderer {
    public:
        virtual ~Renderer() = default;

    protected:
        virtual void render() = 0;
        // Called for each of the pictures drawn in turn, and again for a new
        // size.
        virtual AngleFramebuffer *createFramebufferObject(const QSize &size) = 0;
        // With the window's thread paused.
        virtual void synchronize(AngleItem *) {}
        // The picture to draw this time.
        AngleFramebuffer *framebufferObject() const { return m_target; }

    private:
        friend class AngleNode;
        AngleFramebuffer *m_target = nullptr;
    };

    explicit AngleItem(QQuickItem *parent = nullptr) : QQuickItem(parent) { setFlag(ItemHasContents); }
    virtual Renderer *createRenderer() const = 0;
    void setMirrorVertically(bool mirrored) { m_mirrored = mirrored; }

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *data) override;

private:
    bool m_mirrored = false;
};

#define QQuickFramebufferObject AngleItem
