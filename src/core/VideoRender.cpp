#include "core/VideoRender.h"

#include <QMouseEvent>
#include <QOpenGLShaderProgram>
#include <QWindow>

#include <algorithm>
#include <cmath>

namespace {

const char* kVertexShader = R"(
#version 150
in vec2 aPos;
in vec2 aTex;
out vec2 vTex;
void main()
{
    gl_Position = vec4(aPos, 0.0, 1.0);
    vTex = aTex;
}
)";

const char* kFragmentShader = R"(
#version 150
in vec2 vTex;
out vec4 fragColor;
uniform sampler2D uTexture;
uniform float uBrightness;
uniform float uContrast;
uniform float uSaturation;

void main()
{
    vec4 color = texture(uTexture, vTex);
    vec3 rgb = color.rgb;
    rgb = (rgb - vec3(0.5)) * uContrast + vec3(0.5) + vec3(uBrightness);
    float luminance = dot(rgb, vec3(0.299, 0.587, 0.114));
    rgb = mix(vec3(luminance), rgb, uSaturation);
    fragColor = vec4(clamp(rgb, 0.0, 1.0), color.a);
}
)";

} // namespace

VideoRender::VideoRender(QWidget* parent)
    : QOpenGLWidget(parent)
{
    setMouseTracking(true);
    setFocusPolicy(Qt::NoFocus);
    setAttribute(Qt::WA_OpaquePaintEvent, true);
    setMinimumSize(320, 180);
}

VideoRender::~VideoRender()
{
    makeCurrent();
    releaseResources();
    doneCurrent();
}

void VideoRender::setFrame(const QImage& image, double aspect)
{
    m_image = image;
    if (aspect > 0.0 && std::isfinite(aspect))
        m_aspect = aspect;
    m_textureDirty = true;
    update();
}

void VideoRender::clearFrame()
{
    m_image = QImage();
    m_textureDirty = true;
    update();
}

void VideoRender::setPictureParams(int brightness, int contrast, int saturation)
{
    m_brightness = std::max(-100, std::min(100, brightness));
    m_contrast = std::max(-100, std::min(100, contrast));
    m_saturation = std::max(-100, std::min(100, saturation));
    update();
}

void VideoRender::initializeGL()
{
    initializeOpenGLFunctions();

    glClearColor(0.042f, 0.046f, 0.062f, 1.0f);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_BLEND);

    m_program = new QOpenGLShaderProgram(this);
    m_program->addShaderFromSourceCode(QOpenGLShader::Vertex, kVertexShader);
    m_program->addShaderFromSourceCode(QOpenGLShader::Fragment, kFragmentShader);
    m_program->bindAttributeLocation("aPos", 0);
    m_program->bindAttributeLocation("aTex", 1);
    if (!m_program->link()) {
        qWarning("VideoRender: shader link failed: %s",
                 qPrintable(m_program->log()));
    }

    m_vao.create();
    m_vao.bind();

    m_vbo.create();
    m_vbo.bind();
    m_vbo.setUsagePattern(QOpenGLBuffer::DynamicDraw);
    m_vbo.allocate(16 * static_cast<int>(sizeof(float)));

    if (m_program) {
        m_program->bind();
        m_program->enableAttributeArray(0);
        m_program->setAttributeBuffer(0, GL_FLOAT, 0, 2, 4 * sizeof(float));
        m_program->enableAttributeArray(1);
        m_program->setAttributeBuffer(1, GL_FLOAT, 2 * sizeof(float), 2,
                                      4 * sizeof(float));
        m_program->release();
    }

    m_vao.release();
    m_vbo.release();

    glGenTextures(1, &m_texture);
    glBindTexture(GL_TEXTURE_2D, m_texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glBindTexture(GL_TEXTURE_2D, 0);
}

void VideoRender::resizeGL(int width, int height)
{
    const qreal dpr = devicePixelRatioF();
    glViewport(0, 0, static_cast<GLint>(width * dpr),
               static_cast<GLint>(height * dpr));
}

void VideoRender::uploadTexture()
{
    if (!m_textureDirty || m_image.isNull() || !m_texture)
        return;

    QImage image = m_image;
    if (image.format() != QImage::Format_RGBA8888)
        image = image.convertToFormat(QImage::Format_RGBA8888);

    glBindTexture(GL_TEXTURE_2D, m_texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    glPixelStorei(GL_UNPACK_ROW_LENGTH, static_cast<GLint>(image.bytesPerLine() / 4));
    if (image.size() != m_textureSize) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width(), image.height(), 0,
                     GL_RGBA, GL_UNSIGNED_BYTE, image.constBits());
        m_textureSize = image.size();
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, image.width(), image.height(),
                        GL_RGBA, GL_UNSIGNED_BYTE, image.constBits());
    }
    glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
    glBindTexture(GL_TEXTURE_2D, 0);

    m_textureDirty = false;
}

void VideoRender::paintGL()
{
    glClearColor(0.042f, 0.046f, 0.062f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);

    if (m_image.isNull() || !m_program || !m_program->isLinked())
        return;

    uploadTexture();
    if (!m_texture)
        return;

    const double widgetAspect =
        height() > 0 ? static_cast<double>(width()) / height() : 16.0 / 9.0;
    const double aspect = std::max(0.1, std::min(10.0, m_aspect));

    float sx = 1.0f;
    float sy = 1.0f;
    if (widgetAspect > aspect)
        sx = static_cast<float>(aspect / widgetAspect);
    else
        sy = static_cast<float>(widgetAspect / aspect);

    const float vertices[] = {
        -sx,  sy, 0.0f, 0.0f,
         sx,  sy, 1.0f, 0.0f,
        -sx, -sy, 0.0f, 1.0f,
         sx, -sy, 1.0f, 1.0f,
    };

    m_program->bind();
    m_vao.bind();
    m_vbo.bind();
    m_vbo.write(0, vertices, static_cast<int>(sizeof(vertices)));

    m_program->setUniformValue("uTexture", 0);
    m_program->setUniformValue("uBrightness", m_brightness / 100.0f * 0.5f);
    m_program->setUniformValue("uContrast", 1.0f + m_contrast / 100.0f);
    m_program->setUniformValue("uSaturation", 1.0f + m_saturation / 100.0f);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_texture);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);

    m_vbo.release();
    m_vao.release();
    m_program->release();
}

void VideoRender::releaseResources()
{
    if (m_texture) {
        glDeleteTextures(1, &m_texture);
        m_texture = 0;
    }
    if (m_vbo.isCreated())
        m_vbo.destroy();
    if (m_vao.isCreated())
        m_vao.destroy();
    delete m_program;
    m_program = nullptr;
}

void VideoRender::mouseMoveEvent(QMouseEvent* event)
{
    emit mouseActivity();
    QOpenGLWidget::mouseMoveEvent(event);
}

void VideoRender::mousePressEvent(QMouseEvent* event)
{
    emit mouseActivity();
    if (event->button() == Qt::LeftButton) {
        m_pressPending = true;
        m_pressGlobal = event->globalPosition().toPoint();
    }
    QOpenGLWidget::mousePressEvent(event);
}

void VideoRender::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_pressPending && event->button() == Qt::LeftButton) {
        m_pressPending = false;
        if (rect().contains(event->position().toPoint()))
            emit clicked();
    }
    QOpenGLWidget::mouseReleaseEvent(event);
}

void VideoRender::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        emit doubleClicked();
        event->accept();
        return;
    }
    QOpenGLWidget::mouseDoubleClickEvent(event);
}
