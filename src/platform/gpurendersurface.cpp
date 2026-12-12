#include "gpurendersurface.h"

#include <QtCore/QThread>
#include <bb/cascades/Application>
#include <bb/cascades/ForeignWindowControl>
#include <bb/cascades/Window>

namespace {

const char *const kVertexShader =
    "attribute vec2 a_position;\n"
    "attribute vec2 a_uv;\n"
    "varying vec2 v_uv;\n"
    "void main() { v_uv = a_uv; gl_Position = vec4(a_position, 0.0, 1.0); }\n";

const char *const kFragmentShader =
    "precision mediump float;\n"
    "varying vec2 v_uv;\n"
    "uniform sampler2D u_texture;\n"
    "void main() { gl_FragColor = texture2D(u_texture, v_uv); }\n";

/** Full-screen quad as a triangle strip: x, y, u, v. Texture row 0 is the top of the page. */
const GLfloat kQuad[] = {
    -1.0f,  1.0f, 0.0f, 0.0f,
    -1.0f, -1.0f, 0.0f, 1.0f,
     1.0f,  1.0f, 1.0f, 0.0f,
     1.0f, -1.0f, 1.0f, 1.0f
};

const EGLint kConfigAttributes[] = {
    EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8,
    EGL_SURFACE_TYPE, EGL_WINDOW_BIT, EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT, EGL_NONE
};

const EGLint kContextAttributes[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };

int g_windowCounter = 0;

GLuint compileShader(GLenum type, const char *source)
{
    const GLuint shader = glCreateShader(type);
    glShaderSource(shader, 1, &source, 0);
    glCompileShader(shader);
    GLint ok = GL_FALSE;
    glGetShaderiv(shader, GL_COMPILE_STATUS, &ok);
    if (ok != GL_TRUE) {
        glDeleteShader(shader);
        return 0;
    }
    return shader;
}

/** Initialises the default display and picks an ES 2 window config; no terminate (shared). */
bool chooseConfig(EGLDisplay *display, EGLConfig *config, QString *error)
{
    *display = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (*display == EGL_NO_DISPLAY || eglInitialize(*display, 0, 0) != EGL_TRUE) {
        *error = QString("eglInitialize failed: 0x%1").arg(eglGetError(), 0, 16);
        return false;
    }
    EGLint count = 0;
    if (eglChooseConfig(*display, kConfigAttributes, config, 1, &count) != EGL_TRUE || count < 1) {
        *error = QString("no EGL config for OpenGL ES 2 windows: 0x%1").arg(eglGetError(), 0, 16);
        return false;
    }
    return true;
}

} // namespace

GpuRenderSurface::GpuRenderSurface(QObject *parent)
    : QObject(parent)
    , m_owner(QThread::currentThread())
    , m_screen(0)
    , m_window(0)
    , m_display(EGL_NO_DISPLAY)
    , m_context(EGL_NO_CONTEXT)
    , m_surface(EGL_NO_SURFACE)
    , m_program(0)
    , m_texture(0)
    , m_textureSized(false)
    , m_width(0)
    , m_height(0)
    , m_paused(false)
    , m_pending(false)
    , m_bound(false)
    , m_listener(0)
{
}

GpuRenderSurface::~GpuRenderSurface()
{
    destroyDisplay();
}

QString GpuRenderSurface::backendName() const
{
    return "gpu";
}

bool GpuRenderSurface::fail(const QString &message)
{
    m_error = message;
    return false;
}

bool GpuRenderSurface::onOwnerThread(const char *method)
{
    return QThread::currentThread() == m_owner ||
           fail(QString("%1 called outside the owner thread").arg(method));
}

bool GpuRenderSurface::attachControl(bb::cascades::Control *control)
{
    if (!onOwnerThread("attachControl")) {
        return false;
    }
    bb::cascades::ForeignWindowControl *foreign =
        qobject_cast<bb::cascades::ForeignWindowControl *>(control);
    if (!foreign) {
        return fail("attachControl needs a ForeignWindowControl");
    }
    if (foreign->thread() != m_owner) {
        return fail("the ForeignWindowControl belongs to another thread");
    }
    bb::cascades::Application *app = bb::cascades::Application::instance();
    if (!app || !app->mainWindow()) {
        return fail("no application window group");
    }
    detachControl();
    m_control = foreign;
    m_group = app->mainWindow()->groupId();
    m_windowId = QString("berryreader-native-%1").arg(++g_windowCounter);
    // Cascades binds the control to our window when a window with this group and ID appears.
    foreign->setWindowGroup(m_group);
    foreign->setWindowId(m_windowId);
    connect(foreign, SIGNAL(windowAttached(screen_window_t,QString,QString)),
            this, SLOT(onWindowAttached(screen_window_t,QString,QString)));
    connect(foreign, SIGNAL(windowDetached()), this, SLOT(onWindowDetached()));
    return m_width == 0 || createDisplay();
}

void GpuRenderSurface::detachControl()
{
    if (!onOwnerThread("detachControl")) {
        return;
    }
    destroyDisplay();
    if (m_control) {
        disconnect(m_control, 0, this, 0);
    }
    m_control = 0;
    m_bound = false;
    m_pending = false;
}

bool GpuRenderSurface::resize(int width, int height)
{
    if (!onOwnerThread("resize")) {
        return false;
    }
    if (width < 1 || height < 1 || width > kMaxSurfaceSide || height > kMaxSurfaceSide) {
        return fail(QString("frame size %1x%2 outside 1..%3").arg(width).arg(height).arg(kMaxSurfaceSide));
    }
    if (width == m_width && height == m_height) {
        return true;
    }
    m_canvas = berryreader::core::PixelCanvas();
    m_pixels.assign(static_cast<std::size_t>(width) * height * 4, 0);
    m_width = width;
    m_height = height;
    m_canvas = berryreader::core::PixelCanvas(&m_pixels[0], width, height, width * 4);
    // The window buffers have the frame size: build the display again for the new size.
    if (m_control) {
        destroyDisplay();
        return createDisplay();
    }
    return true;
}

berryreader::core::PixelCanvas *GpuRenderSurface::beginFrame()
{
    if (!onOwnerThread("beginFrame") || !m_canvas.isValid()) {
        return 0;
    }
    return &m_canvas;
}

bool GpuRenderSurface::createDisplay()
{
    if (screen_create_context(&m_screen, SCREEN_APPLICATION_CONTEXT) != 0) {
        m_screen = 0;
        return fail("screen_create_context failed");
    }
    const QByteArray group = m_group.toAscii();
    const QByteArray id = m_windowId.toAscii();
    const int usage = SCREEN_USAGE_OPENGL_ES2;
    const int format = SCREEN_FORMAT_RGBX8888;
    const int size[2] = { m_width, m_height };
    if (screen_create_window_type(&m_window, m_screen, SCREEN_CHILD_WINDOW) != 0) {
        m_window = 0;
        destroyDisplay();
        return fail("screen_create_window_type failed");
    }
    if (screen_join_window_group(m_window, group.constData()) != 0 ||
        screen_set_window_property_cv(m_window, SCREEN_PROPERTY_ID_STRING, id.size(), id.constData()) != 0 ||
        screen_set_window_property_iv(m_window, SCREEN_PROPERTY_USAGE, &usage) != 0 ||
        screen_set_window_property_iv(m_window, SCREEN_PROPERTY_FORMAT, &format) != 0 ||
        screen_set_window_property_iv(m_window, SCREEN_PROPERTY_BUFFER_SIZE, size) != 0 ||
        screen_create_window_buffers(m_window, 2) != 0) {
        destroyDisplay();
        return fail("setting up the Screen window failed");
    }
    EGLConfig config = 0;
    QString error;
    if (!chooseConfig(&m_display, &config, &error)) {
        destroyDisplay();
        return fail(error);
    }
    eglBindAPI(EGL_OPENGL_ES_API);
    m_context = eglCreateContext(m_display, config, EGL_NO_CONTEXT, kContextAttributes);
    m_surface = m_context == EGL_NO_CONTEXT ? EGL_NO_SURFACE
        : eglCreateWindowSurface(m_display, config, static_cast<EGLNativeWindowType>(m_window), 0);
    if (m_surface == EGL_NO_SURFACE) {
        const EGLint code = eglGetError();
        destroyDisplay();
        return fail(QString("EGL context/surface failed: 0x%1").arg(code, 0, 16));
    }
    const bool ok = eglMakeCurrent(m_display, m_surface, m_surface, m_context) == EGL_TRUE &&
                    createGlObjects();
    eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (!ok) {
        destroyDisplay();
        return fail("GLES 2 shader or texture setup failed");
    }
    m_error.clear();
    return true;
}

bool GpuRenderSurface::createGlObjects()
{
    const GLuint vertex = compileShader(GL_VERTEX_SHADER, kVertexShader);
    const GLuint fragment = compileShader(GL_FRAGMENT_SHADER, kFragmentShader);
    if (vertex && fragment) {
        m_program = glCreateProgram();
        glAttachShader(m_program, vertex);
        glAttachShader(m_program, fragment);
        glBindAttribLocation(m_program, 0, "a_position");
        glBindAttribLocation(m_program, 1, "a_uv");
        glLinkProgram(m_program);
    }
    // Flagged for deletion; they live as long as the program.
    glDeleteShader(vertex);
    glDeleteShader(fragment);
    GLint linked = GL_FALSE;
    if (m_program) {
        glGetProgramiv(m_program, GL_LINK_STATUS, &linked);
    }
    if (linked != GL_TRUE) {
        return false;
    }
    glGenTextures(1, &m_texture);
    glBindTexture(GL_TEXTURE_2D, m_texture);
    // Non-power-of-two page sizes: GLES 2 needs clamp-to-edge and no mipmaps for them.
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    m_textureSized = false;
    return glGetError() == GL_NO_ERROR;
}

void GpuRenderSurface::destroyDisplay()
{
    if (m_display != EGL_NO_DISPLAY && m_context != EGL_NO_CONTEXT) {
        if (m_surface != EGL_NO_SURFACE &&
            eglMakeCurrent(m_display, m_surface, m_surface, m_context) == EGL_TRUE) {
            if (m_texture) {
                glDeleteTextures(1, &m_texture);
            }
            if (m_program) {
                glDeleteProgram(m_program);
            }
        }
        eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    }
    if (m_surface != EGL_NO_SURFACE) {
        eglDestroySurface(m_display, m_surface);
    }
    if (m_context != EGL_NO_CONTEXT) {
        eglDestroyContext(m_display, m_context);
    }
    if (m_window) {
        screen_destroy_window(m_window);
    }
    if (m_screen) {
        screen_destroy_context(m_screen);
    }
    m_texture = 0;
    m_program = 0;
    m_textureSized = false;
    m_surface = EGL_NO_SURFACE;
    m_context = EGL_NO_CONTEXT;
    m_display = EGL_NO_DISPLAY;
    m_window = 0;
    m_screen = 0;
}

berryreader::core::PresentOutcome GpuRenderSurface::presentFrame()
{
    using berryreader::core::kPresentFailed;
    using berryreader::core::kPresentShown;
    using berryreader::core::kPresentWaiting;
    if (!onOwnerThread("presentFrame")) {
        return kPresentFailed;
    }
    if (!m_canvas.isValid()) {
        fail("no frame (resize first)");
        return kPresentFailed;
    }
    if (m_paused) {
        m_pending = true;
        return kPresentWaiting;
    }
    if (m_surface == EGL_NO_SURFACE) {
        if (m_control) {
            // The control exists and its window is still being attached: shown on attach.
            m_pending = true;
            return kPresentWaiting;
        }
        fail("not attached");
        return kPresentFailed;
    }
    if (eglMakeCurrent(m_display, m_surface, m_surface, m_context) != EGL_TRUE) {
        fail(QString("eglMakeCurrent failed: 0x%1").arg(eglGetError(), 0, 16));
        return kPresentFailed;
    }
    glViewport(0, 0, m_width, m_height);
    glUseProgram(m_program);
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_texture);
    glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    if (!m_textureSized) {
        glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, m_width, m_height, 0, GL_RGBA, GL_UNSIGNED_BYTE, &m_pixels[0]);
        m_textureSized = true;
    } else {
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, m_width, m_height, GL_RGBA, GL_UNSIGNED_BYTE, &m_pixels[0]);
    }
    glUniform1i(glGetUniformLocation(m_program, "u_texture"), 0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), kQuad);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 4 * sizeof(GLfloat), kQuad + 2);
    glEnableVertexAttribArray(0);
    glEnableVertexAttribArray(1);
    glDrawArrays(GL_TRIANGLE_STRIP, 0, 4);
    const GLenum glError = glGetError();
    const EGLBoolean swapped = eglSwapBuffers(m_display, m_surface);
    eglMakeCurrent(m_display, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (glError != GL_NO_ERROR || swapped != EGL_TRUE) {
        fail(QString("draw failed: GL 0x%1, swap %2").arg(glError, 0, 16).arg(swapped));
        return kPresentFailed;
    }
    m_pending = false;
    return kPresentShown;
}

void GpuRenderSurface::setPaused(bool paused)
{
    if (!onOwnerThread("setPaused") || paused == m_paused) {
        return;
    }
    m_paused = paused;
    if (!paused && m_pending && m_surface != EGL_NO_SURFACE) {
        if (presentFrame() == berryreader::core::kPresentShown && m_listener) {
            m_listener->onWaitingFrameShown();
        }
    }
}

QString GpuRenderSurface::lastError() const
{
    return m_error;
}

void GpuRenderSurface::onWindowAttached(screen_window_t window, const QString &group, const QString &id)
{
    Q_UNUSED(group);
    m_bound = window == m_window && id == m_windowId;
    if (m_bound && m_pending && !m_paused) {
        if (presentFrame() == berryreader::core::kPresentShown && m_listener) {
            m_listener->onWaitingFrameShown();
        }
    }
}

void GpuRenderSurface::onWindowDetached()
{
    m_bound = false;
}

bool GpuRenderSurface::probeDisplay(QString *details)
{
    screen_context_t screen = 0;
    if (screen_create_context(&screen, SCREEN_APPLICATION_CONTEXT) != 0) {
        *details = "screen_create_context failed";
        return false;
    }
    screen_destroy_context(screen);
    EGLDisplay display = EGL_NO_DISPLAY;
    EGLConfig config = 0;
    QString error;
    if (!chooseConfig(&display, &config, &error)) {
        *details = error;
        return false;
    }
    *details = QString("EGL %1 (%2), OpenGL ES 2 window config available")
                   .arg(QString::fromLatin1(eglQueryString(display, EGL_VERSION)),
                        QString::fromLatin1(eglQueryString(display, EGL_VENDOR)));
    return true;
}
