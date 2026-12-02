#pragma once

#include <QImage>
#include <QOpenGLBuffer>
#include <QOpenGLFunctions>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLWidget>

#include <memory>

class QOpenGLShaderProgram;

// QOpenGLWidget based video surface.  The current frame is uploaded as an
// RGBA texture and drawn as a letterboxed quad with color adjustments applied
// in the fragment shader.
class VideoRender : public QOpenGLWidget, protected QOpenGLFunctions {
    Q_OBJECT

public:
    explicit VideoRender(QWidget* parent = nullptr);
    ~VideoRender() override;

    void setFrame(const QImage& image, double aspect);
    void clearFrame();

    QImage currentImage() const { return m_image; }
    double videoAspect() const { return m_aspect; }

    void setPictureParams(int brightness, int contrast, int saturation);
    int brightness() const { return m_brightness; }
    int contrast() const { return m_contrast; }
    int saturation() const { return m_saturation; }

    // 窗口拖动开始时调用，避免拖动结束被误判为单击而暂停。
    void cancelPendingClick() { m_pressPending = false; }

signals:
    void mouseActivity();
    void doubleClicked();
    void clicked();

protected:
    void initializeGL() override;
    void paintGL() override;
    void resizeGL(int width, int height) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;

private:
    void uploadTexture();
    void releaseResources();

    QImage m_image;
    double m_aspect = 16.0 / 9.0;
    bool m_textureDirty = false;
    bool m_pressPending = false;
    QPoint m_pressGlobal;
    QSize m_textureSize;

    GLuint m_texture = 0;
    QOpenGLShaderProgram* m_program = nullptr;
    QOpenGLBuffer m_vbo{QOpenGLBuffer::VertexBuffer};
    QOpenGLVertexArrayObject m_vao;

    int m_brightness = 0;
    int m_contrast = 0;
    int m_saturation = 0;
};
