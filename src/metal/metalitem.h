#pragma once
// Stands in for QQuickFramebufferObject: a Qt Quick item the engine draws
// into a picture that Qt, drawing with Metal too, shows as it is.
#include <QQuickItem>

#include "metalgl.h"

class MetalItem : public QQuickItem {
    Q_OBJECT

public:
    // Lives on the thread that draws, with its context current in every call.
    class Renderer {
    public:
        virtual ~Renderer() = default;

    protected:
        virtual void render() = 0;
        // Called again for a new size.
        virtual MetalFramebuffer *createFramebufferObject(const QSize &size) = 0;
        // With the window's thread paused.
        virtual void synchronize(MetalItem *) {}
        MetalFramebuffer *framebufferObject() const { return m_target.get(); }

    private:
        friend class MetalNode;
        std::unique_ptr<MetalFramebuffer> m_target;
    };

    explicit MetalItem(QQuickItem *parent = nullptr) : QQuickItem(parent) { setFlag(ItemHasContents); }
    virtual Renderer *createRenderer() const = 0;
    void setMirrorVertically(bool mirrored) { m_mirrored = mirrored; }

protected:
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *data) override;
    void itemChange(ItemChange change, const ItemChangeData &data) override;

private:
    bool m_mirrored = false;
};

#define QQuickFramebufferObject MetalItem
