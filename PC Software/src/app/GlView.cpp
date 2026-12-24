#include <QApplication>
#include "HoverButton.h"
#include <QPainter>
#include "GlView.h"

#include <QOpenGLShaderProgram>
#include <QOpenGLBuffer>
#include <QOpenGLVertexArrayObject>
#include <QMouseEvent>
#include <QWheelEvent>
#include <QTimer>
#include <QDebug>
#include <QFile>
#include <QDir>
#include <QtMath>
#include <QJsonArray>
#include <QJsonDocument>

namespace {

const char* kVert = R"(#version 330 core
layout(location = 0) in vec3 aPos;
layout(location = 1) in vec3 aNormal;

uniform bool uFloor;
uniform bool uOfflineOverlay;
uniform mat4 uModel;
uniform mat4 uPart;
uniform mat4 uView;
uniform mat4 uProj;
uniform mat3 uNormalMat;

out vec3 vNormal;
out vec3 vWorld;
out vec3 vLocal;

void main()
{
    if(uOfflineOverlay){
        const vec2 triangle[3]=vec2[3](vec2(-1,-1),vec2(3,-1),vec2(-1,3));
        gl_Position=vec4(triangle[gl_VertexID],0,1);
        return;
    }
    vLocal = (uPart * vec4(aPos,1)).xyz;
    if (uFloor) {
        const vec2 corners[4] = vec2[4](vec2(-4,-4),vec2(4,-4),vec2(-4,4),vec2(4,4));
        vec2 xz = corners[gl_VertexID];
        vWorld = vec3(xz.x,-0.964,xz.y);
        vNormal = vec3(0,1,0);
        gl_Position = uProj*uView*vec4(vWorld,1);
        return;
    }
    vec4 wp = uModel * vec4(vLocal, 1.0);
    vWorld  = wp.xyz;
    vNormal = uNormalMat * mat3(uPart) * aNormal;
    gl_Position = uProj * uView * wp;
}
)";

const char* kFrag = R"(#version 330 core
in vec3 vNormal;
in vec3 vWorld;
in vec3 vLocal;
out vec4 fragColor;

uniform vec3 uBase;
uniform int uPick;
uniform vec3 uLed[10];
uniform bool uEmitter;
uniform int uShellPart;
const vec2 locations[10] = vec2[10](
    vec2(-.460,-.797),vec2(.460,-.797),vec2(.797,-.460),vec2(.920,0),
    vec2(.797,.460),vec2(.460,.797),vec2(-.460,.797),vec2(-.797,.460),
    vec2(-.920,0),vec2(-.797,-.460));
uniform mat4 uModel;
uniform bool uDiffuser;
uniform sampler2D uBehindLens;
uniform bool uDark;
uniform bool uMetal;
uniform bool uFloor;
uniform bool uOfflineOverlay;
uniform vec3  uLightDir;
uniform vec3  uEye;

void main()
{
    if(uOfflineOverlay){
        vec3 background=uDark?vec3(38,40,45)/255.0:vec3(.98);
        fragColor=vec4(background,.68);
        return;
    }
    if (uFloor) {
        float distanceToBase = length(vWorld.xz);
        float contact = 1.0-smoothstep(1.40,1.68,distanceToBase);
        float spread = 1.0-smoothstep(.95,2.2,length(vWorld.xz-vec2(-.08,-.08)));
        float opacity = (uDark ? .40 : .20)*contact + (uDark ? .31 : .13)*spread;
        fragColor = vec4(.016,.018,.026,opacity);
        return;
    }
    if (uPick > 0) { fragColor = vec4(float(uPick)/255.0,0,0,1); return; }
    vec3 N = normalize(vNormal);
    vec3 V = normalize(uEye - vWorld);

    // 网格 winding 不统一时法线可能朝内；按视线方向翻正，
    // 这样不管 STL 怎么导出的都能正确着色。
    if (dot(N, V) < 0.0) N = -N;

    vec3 L = normalize(uLightDir);
    vec3 H = normalize(L + V);

    float diff = max(dot(N, L), 0.0);
    float spec = pow(max(dot(N, H), 0.0), 48.0);

    // 半球环境光 + 主光 + 高光，模拟产品渲染的柔光
    float hemi = 0.5 + 0.5 * N.y;
    vec3 col = uBase * (0.42 + 0.26 * hemi + 0.46 * diff) + vec3(0.26) * spec;

    if (uMetal) {
        // Finite studio lights soften the highlights as the curved housing turns away.
        vec3 keyDirection = normalize(vec3(2.7, 4.1, 5.6) - vWorld);
        vec3 fillDirection = normalize(vec3(-4.5, 2.7, -2.2) - vWorld);
        vec3 keyHalf = normalize(keyDirection + V);
        vec3 fillHalf = normalize(fillDirection + V);
        float keyLight = pow(max(dot(N,keyHalf),0.0), 24.0) * max(dot(N,keyDirection),0.0);
        float fillLight = pow(max(dot(N,fillHalf),0.0), 12.0) * max(dot(N,fillDirection),0.0);
        col = uBase * ((uDark ? .48 : .62) + .32*hemi + .22*diff)
            + vec3(.50,.50,.53)*keyLight + vec3(.27,.29,.32)*fillLight;
        vec3 R = reflect(-V,N);
        float topBox = smoothstep(.56,.95,dot(R,normalize(vec3(-.28,.89,-.35))));
        float sideBox = smoothstep(.42,.96,dot(R,normalize(vec3(.85,.22,-.62))));
        float fresnel = pow(1.0-clamp(dot(N,V),0.0,1.0),2.4);
        col += vec3(.21,.23,.26)*topBox + vec3(.16,.19,.23)*sideBox;
        col += vec3(.15,.17,.20)*fresnel;
    } else if (uDark) {
        col = uBase*(.38+.33*hemi+.56*diff) + vec3(.19,.21,.25)*spec;
    }
    vec3 scatter = vec3(0);
    vec3 direct = vec3(0);
    float nearest = 1e5;
    int emitter = 0;
    for (int i=0; i<10; ++i) {
        vec3 delta = vec3(locations[i].x,-.1112,locations[i].y) - vLocal;
        float d2 = dot(delta,delta);
        if (d2 < nearest) { nearest = d2; emitter = i; }
        float attenuation = .040/(.034+d2);
        scatter += uLed[i]*attenuation;
        vec3 direction = mat3(uModel)*delta * inversesqrt(max(d2,.00001));
        direct += uLed[i]*attenuation*max(dot(N,direction),0.0);
    }
    if (uDiffuser) {
        // Spread light along the guide while retaining each package's bright core.
        vec2 tangentOffset = vLocal.xz - locations[emitter];
        vec2 tangent = normalize(vec2(-locations[emitter].y,locations[emitter].x));
        float along = dot(tangentOffset,tangent);
        float halo = exp(-along*along/.014);
        vec3 lamp = uLed[emitter];
        float grazing = 1.0-clamp(dot(N,V),0.0,1.0);
        // Fine concentric ridges of the printed clear guide. Filter the bands
        // at their projected pixel footprint so they fade smoothly when zoomed out.
        float rings=length(vLocal.xz)*72.0;
        float detail=1.0-smoothstep(.18,.68,fwidth(rings));
        float ridge=cos(6.283185*rings)*detail;
        float haze=.38+.20*grazing*grazing+.045*ridge;
        vec3 surface=vec3(.52+.22*hemi+.16*diff+.10*ridge);
        vec2 pixel=1.0/vec2(textureSize(uBehindLens,0));
        vec2 uv=gl_FragCoord.xy*pixel;
        vec2 blur=pixel*clamp(0.019/max(fwidth(vLocal.x)+fwidth(vLocal.z),.0001),1.3,6.0);
        vec3 through=.24*texture(uBehindLens,uv).rgb;
        through+=.19*(texture(uBehindLens,uv+blur).rgb+texture(uBehindLens,uv-blur).rgb
                     +texture(uBehindLens,uv+vec2(blur.x,-blur.y)).rgb
                     +texture(uBehindLens,uv+vec2(-blur.x,blur.y)).rgb);
        vec3 glow=scatter*.55+lamp*(.23+.78*halo);
        // As the guide lights up, reserve display headroom for the emitted
        // color. Keep the ridges and the scene behind them visible at low light.
        float intensity=max(glow.r,max(glow.g,glow.b));
        vec3 substrate=mix(through,surface,haze);
        vec3 lit=substrate/(1.0+3.0*intensity)+glow;
        fragColor=vec4(lit/max(1.0,max(lit.r,max(lit.g,lit.b))),1.0);
    } else if (uEmitter) {
        vec3 lamp = uLed[emitter];
        float peak = max(lamp.r,max(lamp.g,lamp.b));
        fragColor = vec4(lamp*min(1.35,1.0/max(peak,.001)),1);
    } else {
        vec3 reflected = vec3(0);
        if(uShellPart==0 || uShellPart==3){
            float radius=length(vLocal.xz);
            float exposure=(1.0-smoothstep(.05,.32,abs(radius-1.05)))
                          *(1.0-smoothstep(.04,.37,abs(vLocal.y-.025)));
            float facing=1.0-clamp(dot(N,V),0.0,1.0);
            // The polished lower lip picks up the ring over a wider angle
            // than the comparatively matte upper housing.
            float lip=uShellPart==0 ? 1.0-smoothstep(.18,.39,vLocal.y) : .27;
            reflected=exposure*(direct*.55+scatter*(.22+.60*lip+.20*facing));
        }
        vec3 lit=col+reflected;
        fragColor=vec4(lit/max(1.0,max(lit.r,max(lit.g,lit.b))),1);
    }
}
)";

}  // namespace

namespace {

void modelLog(const char* s)
{
    QFile f(QDir::tempPath() + QStringLiteral("/orbi-model.log"));
    if (f.open(QIODevice::Append)) {
        f.write(s);
        f.write("\n");
    }
}

}  // namespace

class GuideLines final : public QWidget {
public:
    explicit GuideLines(QWidget* parent):QWidget(parent){setAttribute(Qt::WA_TransparentForMouseEvents);}
    std::array<QLine,4> lines{};
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        for(const QLine& line:lines){
            if(line.isNull())continue;
            p.setPen(QPen(QColor("#859994"),1));p.drawLine(line);
            p.setPen(QPen(Qt::white,1.5));p.setBrush(QApplication::palette().color(QPalette::Highlight));p.drawEllipse(line.p1(),4,4);
        }
    }
};

void GlView::setLabels(const QStringList& labels,int active){
    for(int i=0;i<4;++i){
        m_labels[i]->setText(labels[i]);m_labels[i]->setChecked(i==active);m_labels[i]->adjustSize();
    }
    update();
}
void GlView::setGuides(bool visible){
    m_guides=visible;
    m_leaders->setVisible(visible);
    for(int i=0;i<4;++i)m_labels[i]->setVisible(visible && (!m_buttonView || i==1 || i==2));
    update();
}
void GlView::positionGuides(const QMatrix4x4& transform){
    if(!m_guides || m_topView)return;
    const QVector3D anchors[]={{0,1.12f,0},{1.39f,-.12f,0},{-1.39f,-.12f,0},{.48f,-.10f,.91f}};
    auto* leaders=static_cast<GuideLines*>(m_leaders);
    leaders->setGeometry(rect());
    const auto oldLines=leaders->lines;
    std::array<QRect,4> placed{};
    for(int i=0;i<4;++i){
        if(m_labels[i]->isHidden()){leaders->lines[i]={};continue;}
        auto ndc=transform.map(i==0?m_joystickPose.map(anchors[i]):anchors[i]);
        QPoint dot(qRound((1+ndc.x())*.5*width()),qRound((1-ndc.y())*.5*height()));
        auto* b=m_labels[i];
        const bool left=dot.x()<width()/2 || (i==3 && dot.x()<width()*.57);
        int x=left?dot.x()-b->width()-26:dot.x()+26;
        int y=dot.y()-b->height()/2+(i==0?-27:i==3?24:0);
        QRect label(QPoint(qBound(0,x,qMax(0,width()-b->width())),qBound(0,y,qMax(0,height()-b->height()))),b->size());
        for(int j=0;j<i;++j)if(label.intersects(placed[j]))label.moveTop(qBound(0,placed[j].bottom()+5,qMax(0,height()-b->height())));
        placed[i]=label;b->move(label.topLeft());
        leaders->lines[i]=QLine(dot,QPoint(left?label.right():label.left(),label.center().y()));
    }
    if(leaders->lines!=oldLines)leaders->update();
}

GlView::GlView(QWidget* parent)
    : QOpenGLWidget(parent)
{
    for(auto* animation:{&m_orbit,&m_buttonOrbit}){
        animation->setDuration(260);
        animation->setEasingCurve(QEasingCurve::InOutCubic);
        animation->setStartValue(0.f);
        animation->setEndValue(1.f);
        connect(animation,&QVariantAnimation::valueChanged,this,[this]{update();});
    }
    connect(&m_orbit,&QVariantAnimation::finished,this,&GlView::orbitFinished);
    m_leaders=new GuideLines(this);
    for(int i=0;i<4;++i){
        auto* b=new HoverButton(this);
        b->setObjectName("PartLabel");b->setCheckable(true);b->setCursor(Qt::PointingHandCursor);
        addControlShadow(b);
        m_labels[i]=b;
        connect(b,&QPushButton::clicked,this,[this,i]{emit partClicked(i);});
    }
    setGuides(false);

    modelLog("GlView ctor: entered");
    setMinimumSize(360, 360);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    setCursor(Qt::OpenHandCursor);
    setFocusPolicy(Qt::StrongFocus);
    modelLog("GlView ctor: finished");
}

static void moveCamera(QVariantAnimation& orbit,bool on,bool visible)
{
    orbit.setDirection(on?QAbstractAnimation::Forward:QAbstractAnimation::Backward);
    if(visible){
        if(orbit.state()!=QAbstractAnimation::Running)orbit.start();
    } else {
        orbit.stop();
        orbit.setCurrentTime(on?orbit.duration():0);
    }
}
void GlView::setTopView(bool on){
    if(m_topView==on)return;
    m_topView=on;
    moveCamera(m_orbit,on,isVisible());
}
void GlView::setButtonView(bool on){
    if(m_buttonView==on)return;
    m_buttonView=on;
    moveCamera(m_buttonOrbit,on,isVisible());
}

GlView::~GlView()
{
    makeCurrent();

    if(m_behindLens)glDeleteTextures(1,&m_behindLens);
    delete m_modelVao;
    delete m_modelVbo;
    delete m_vao;
    delete m_vbo;
    delete m_ibo;
    delete m_prog;
    doneCurrent();
}

void GlView::setLedColors(const orbi::core::OrbiFrame::LedColors& colors)
{
    if (m_ledColors == colors) return;
    m_ledColors = colors;
    update();
}

void GlView::setJoystickPose(const orbi::core::OrbiFrame& frame)
{
    using Frame = orbi::core::OrbiFrame;
    // Invert the default firmware position-mode calibration.
    auto physical = [&](Frame::Axis axis) {
        const float value = qBound(-1.f, float(frame.axis[axis])/Frame::kLogicalMax, 1.f);
        if (value == 0.f) return 0.f;
        const bool linear = axis <= Frame::Z;
        const float dead = linear ? .060f : .0075f;
        const float limit = linear ? 1.5f : .14f;
        return std::copysign(dead + std::abs(value)*(limit-dead), value);
    };
    // Mesh export uses 40 units/metre with its origin 24 mm above the base.
    constexpr float unitsPerMm = .040f;
    const QVector3D pivot(0, (41.f-24.f)*unitsPerMm, 0);
    QMatrix4x4 pose;
    pose.translate(unitsPerMm*QVector3D(physical(Frame::X),physical(Frame::Z),-physical(Frame::Y)));
    pose.translate(pivot);
    pose.rotate(qRadiansToDegrees(-physical(Frame::Rz)),0,-1,0);
    pose.rotate(qRadiansToDegrees(-physical(Frame::Ry)),0,0,1);
    pose.rotate(qRadiansToDegrees(physical(Frame::Rx)),1,0,0);
    pose.translate(-pivot);
    if (pose == m_joystickPose) return;
    m_joystickPose = pose;
    update();
}

void GlView::setAutoSpin(bool on)
{
    m_autoSpin = on;
    if (on) {
        auto* t = new QTimer(this);
        connect(t, &QTimer::timeout, this, [this] {
            m_spinAngle += 0.6f;
            update();
        });
        t->start(33);
    }
}

// ------------------------------------------------------------------ GL

void GlView::buildCube()
{
    // 24 顶点 / 36 索引，每面独立法线
    struct V { float p[3]; float n[3]; };
    const float s = 1.0f;

    const V verts[] = {
        // +X
        {{ s,-s,-s},{ 1, 0, 0}}, {{ s,-s, s},{ 1, 0, 0}}, {{ s, s, s},{ 1, 0, 0}}, {{ s, s,-s},{ 1, 0, 0}},
        // -X
        {{-s,-s, s},{-1, 0, 0}}, {{-s,-s,-s},{-1, 0, 0}}, {{-s, s,-s},{-1, 0, 0}}, {{-s, s, s},{-1, 0, 0}},
        // +Y
        {{-s, s,-s},{-0, 1, 0}}, {{ s, s,-s},{ 0, 1, 0}}, {{ s, s, s},{ 0, 1, 0}}, {{-s, s, s},{ 0, 1, 0}},
        // -Y
        {{-s,-s, s},{ 0,-1, 0}}, {{ s,-s, s},{ 0,-1, 0}}, {{ s,-s,-s},{ 0,-1, 0}}, {{-s,-s,-s},{ 0,-1, 0}},
        // +Z
        {{-s,-s, s},{ 0, 0, 1}}, {{ s,-s, s},{ 0, 0, 1}}, {{ s, s, s},{ 0, 0, 1}}, {{-s, s, s},{ 0, 0, 1}},
        // -Z
        {{ s,-s,-s},{ 0, 0,-1}}, {{-s,-s,-s},{ 0, 0,-1}}, {{-s, s,-s},{ 0, 0,-1}}, {{ s, s,-s},{ 0, 0,-1}},
    };

    const unsigned int idx[] = {
         0, 1, 2,  0, 2, 3,
         4, 5, 6,  4, 6, 7,
         8, 9,10,  8,10,11,
        12,13,14, 12,14,15,
        16,17,18, 16,18,19,
        20,21,22, 20,22,23,
    };

    m_indexCount = int(sizeof(idx) / sizeof(idx[0]));

    m_vao = new QOpenGLVertexArrayObject;
    m_vao->create();
    m_vao->bind();

    m_vbo = new QOpenGLBuffer(QOpenGLBuffer::VertexBuffer);
    m_vbo->create();
    m_vbo->bind();
    m_vbo->allocate(verts, sizeof(verts));

    m_ibo = new QOpenGLBuffer(QOpenGLBuffer::IndexBuffer);
    m_ibo->create();
    m_ibo->bind();
    m_ibo->allocate(idx, sizeof(idx));

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(V), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, sizeof(V), (void*)(sizeof(float) * 3));

    m_vao->release();
    m_vbo->release();
    m_ibo->release();
}

void GlView::initializeGL()
{
    modelLog("initializeGL: entered");
    initializeOpenGLFunctions();
    modelLog("initializeGL: functions ok");

    glGenTextures(1,&m_behindLens);
    glBindTexture(GL_TEXTURE_2D,m_behindLens);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MIN_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_MAG_FILTER,GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_S,GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D,GL_TEXTURE_WRAP_T,GL_CLAMP_TO_EDGE);
    glEnable(GL_DEPTH_TEST);
    // 不剔除背面：STL/3MF 的三角形 winding 不一定统一，
    // 靠 depth test 遮挡 + shader 里翻转法线来处理。
    glDisable(GL_CULL_FACE);

    m_prog = new QOpenGLShaderProgram;
    m_prog->addShaderFromSourceCode(QOpenGLShader::Vertex, kVert);
    m_prog->addShaderFromSourceCode(QOpenGLShader::Fragment, kFrag);
    m_prog->link();

    buildCube();
    modelLog("initializeGL: cube built");
    buildModel();
}

bool GlView::buildModel()
{
    auto log = [](const char* s) { modelLog(s); };

    log("buildModel: enter");

    QByteArray vertices;
    m_counts.clear();
    for (int i=0; i<7; ++i) {
        QFile file(QStringLiteral(":/art/part%1.mesh").arg(i));
        if (!file.open(QIODevice::ReadOnly) || file.size() % (18*sizeof(float)) != 0)
            return false;
        QByteArray part = file.readAll();
        m_counts.append(int(part.size() / (6*sizeof(float))));
        vertices += part;
    }

    QFile mesh(":/art/internal.meshz");
    QFile manifest(":/art/internal.json");
    if (!mesh.open(QIODevice::ReadOnly) || !manifest.open(QIODevice::ReadOnly)) return false;
    const QByteArray internal = qUncompress(mesh.readAll());
    int total = 0;
    m_internalColors.clear();
    for (const auto& item : QJsonDocument::fromJson(manifest.readAll()).array()) {
        const auto batch = item.toArray();
        int count = batch.at(0).toInt();
        if (count <= 0 || count % 3 || batch.size() != 4) return false;
        total += count;
        m_counts.append(count);
        m_internalColors.append(QVector3D(batch[1].toDouble(),batch[2].toDouble(),batch[3].toDouble()));
    }
    if (internal.isEmpty() || total * 6 * sizeof(float) != internal.size()) return false;
    vertices += internal;
    log("buildModel: creating VAO/VBO");

    m_modelVao = new QOpenGLVertexArrayObject;
    if (!m_modelVao->create()) {
        log("buildModel: VAO failed");
        return false;
    }
    m_modelVbo = new QOpenGLBuffer(QOpenGLBuffer::VertexBuffer);
    if (!m_modelVbo->create()) {
        log("buildModel: VBO failed");
        return false;
    }

    m_modelVao->bind();
    m_modelVbo->bind();
    log("buildModel: allocating");
    m_modelVbo->allocate(vertices.data(), int(vertices.size()));
    log("buildModel: allocated");

    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 6*sizeof(float), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 3, GL_FLOAT, GL_FALSE, 6*sizeof(float),
                          (void*)(sizeof(float) * 3));
    log("buildModel: attribs set");

    m_modelVao->release();
    m_modelVbo->release();

    m_haveModel = true;
    return true;
}

void GlView::resizeGL(int w, int h)
{
    glViewport(0, 0, w, h);
}

void GlView::paintGL()
{
    glEnable(GL_DEPTH_TEST);
    const float dpr = devicePixelRatioF();
    glViewport(0, 0, int(width() * dpr), int(height() * dpr));

    // 浅色背景（跟界面主题一致）
    if (m_picking) glClearColor(0,0,0,1);
    else if (m_dark) glClearColor(38.f/255,40.f/255,45.f/255,1);
    else glClearColor(.98f,.98f,.98f,1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

    if (!m_prog || !m_vao)
        return;

    QMatrix4x4 proj;
    // Calibrated against the 1600 x 1200 product render at the initial orbit.
    const float imageScale=.84f*std::min(width()/1600.f,height()/1200.f);
    const float pixelsPerUnit=308.f*imageScale*(15.2f/m_dist);
    const float originY=(height()-1200*imageScale)*.38f+622*imageScale;
    const float t=m_orbit.currentValue().toFloat();
    const float axisScale=173.f*.95f*std::min(width()/960.f,height()/840.f);
    const float scale=std::lerp(pixelsPerUnit,axisScale,t);
    const float centerY=std::lerp((originY-height()*.5f)/pixelsPerUnit,-30.f/173.f,t);
    const float halfW=width()/(2*scale),halfH=height()/(2*scale);
    proj.ortho(-halfW,halfW,centerY-halfH,centerY+halfH,.1f,m_dist+8.f);

    QMatrix4x4 view;
    const float side=m_buttonOrbit.currentValue().toFloat();
    const float yawR=qDegreesToRadians(std::lerp(m_yaw+t*std::remainder(45.f-m_yaw,360.f),m_yaw+std::remainder(-m_yaw,360.f),side));
    const float pitchR=qDegreesToRadians(std::lerp(std::lerp(m_pitch,50.f,t),76.f,side));
    const QVector3D eye(m_dist * std::cos(pitchR) * std::sin(yawR),
                        m_dist * std::sin(pitchR),
                        m_dist * std::cos(pitchR) * std::cos(yawR));
    const QVector3D target(0,.68f*t,0);
    view.lookAt(eye+target,target,QVector3D(0,1,0));

    QMatrix4x4 model;
    model.rotate(m_spinAngle, 0, 1, 0);
    if(!m_picking)positionGuides(proj*view*model);
    const QMatrix3x3 normalMat = model.normalMatrix();

    m_prog->bind();
    QVector3D colors[10];
    for (size_t i=0; i<m_ledColors.size(); ++i) {
        const auto& rgb = m_ledColors[i];
        colors[i] = QVector3D(rgb[0],rgb[1],rgb[2])/255.f;
    }
    m_prog->setUniformValueArray("uLed",colors,10);
    m_prog->setUniformValue("uDark", m_dark);

    m_prog->setUniformValue("uProj",  proj);
    m_prog->setUniformValue("uView",  view);
    const QMatrix4x4 neutral;
    m_prog->setUniformValue("uPart", neutral);
    m_prog->setUniformValue("uModel", model);
    m_prog->setUniformValue("uNormalMat", normalMat);
    m_prog->setUniformValue("uBase", QVector3D(0.62f, 0.64f, 0.70f));
    m_prog->setUniformValue("uLightDir", QVector3D(-0.45f, 0.80f, 0.55f));
    m_prog->setUniformValue("uEye", eye);

    if (m_haveModel && m_modelVao) {
        m_modelVao->bind();
        if (!m_picking && eye.y() > -.964f && !m_interiorVisible) {
            m_prog->setUniformValue("uFloor", true);
            glDepthMask(GL_FALSE);
            glEnable(GL_BLEND);
            glBlendFuncSeparate(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA,GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
            glDrawArrays(GL_TRIANGLE_STRIP,0,4);
            glDisable(GL_BLEND);
            glDepthMask(GL_TRUE);
            m_prog->setUniformValue("uFloor", false);
        }
        static const QVector3D colors[] = {
            {.19f,.20f,.24f}, {.55f,.57f,.61f}, {.55f,.57f,.61f},
            {.23f,.25f,.30f}, {.14f,.15f,.18f}, {.06f,.78f,.87f}, {.17f,.17f,.18f}
        };
        constexpr int diffuser = 5;
        int diffuserStart = 0;
        m_prog->setUniformValue("uDiffuser", false);
        int first=0;
        for(int i=0;i<m_counts.size();++i){
            if (i == diffuser) diffuserStart = first;
            const bool cover = i == 0 || i == 3 || i == 4;
            if (i == diffuser || (m_interiorVisible && !m_topView && cover)) {
                first += m_counts[i];
                continue;
            }
            m_prog->setUniformValue("uPick", m_picking ? qMin(i+1, 8) : 0);
            const bool emitter = i>=7 && m_internalColors[i-7]==QVector3D(.08f,1,1);
            m_prog->setUniformValue("uEmitter",emitter);
            m_prog->setUniformValue("uMetal", i < 5);
            m_prog->setUniformValue("uShellPart",i);
            m_prog->setUniformValue("uBase",i < 7 ? colors[i] : m_internalColors[i-7]);
            if (i == 0) m_prog->setUniformValue("uPart", m_joystickPose);
            glDrawArrays(GL_TRIANGLES,first,m_counts[i]);
            if (i == 0) m_prog->setUniformValue("uPart", neutral);
            first+=m_counts[i];
        }
        // Seat the visible face just above the LED packages in the upper opening.
        QMatrix4x4 lensPose;
        lensPose.translate(0,.080f,0);
        m_prog->setUniformValue("uPart",lensPose);
        if(m_picking){
            m_prog->setUniformValue("uPick",6);
        } else {
            glActiveTexture(GL_TEXTURE0);
            glBindTexture(GL_TEXTURE_2D,m_behindLens);
            const QSize pixels(int(width()*dpr),int(height()*dpr));
            if(m_lensBufferSize!=pixels){
                glTexImage2D(GL_TEXTURE_2D,0,GL_RGBA8,pixels.width(),pixels.height(),0,GL_RGBA,GL_UNSIGNED_BYTE,nullptr);
                m_lensBufferSize=pixels;
            }
            glCopyTexSubImage2D(GL_TEXTURE_2D,0,0,0,0,0,pixels.width(),pixels.height());
            m_prog->setUniformValue("uBehindLens",0);
            m_prog->setUniformValue("uDiffuser",true);
        }
        glDrawArrays(GL_TRIANGLES,diffuserStart,m_counts[diffuser]);
        m_prog->setUniformValue("uDiffuser",false);
        m_prog->setUniformValue("uPart",neutral);
        m_modelVao->release();
    } else {
        m_vao->bind();
        glDrawElements(GL_TRIANGLES, m_indexCount, GL_UNSIGNED_INT, nullptr);
        m_vao->release();
    }

    if(!isEnabled() && !m_picking){
        // Include the offline tint in the framebuffer captured by page transitions.
        m_vao->bind();
        m_prog->setUniformValue("uOfflineOverlay",true);
        glDisable(GL_DEPTH_TEST);
        glEnable(GL_BLEND);
        glBlendFuncSeparate(GL_SRC_ALPHA,GL_ONE_MINUS_SRC_ALPHA,GL_ONE,GL_ONE_MINUS_SRC_ALPHA);
        glDrawArrays(GL_TRIANGLES,0,3);
        glDisable(GL_BLEND);
        glEnable(GL_DEPTH_TEST);
        m_prog->setUniformValue("uOfflineOverlay",false);
        m_vao->release();
    }
    m_prog->release();
}

// ------------------------------------------------------------------ 交互

void GlView::mousePressEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton) {
        m_press=e->pos();
        m_moved=false;
        m_dragging = true;
        m_lastPos  = e->pos();
        setCursor(Qt::ClosedHandCursor);
    }
}

void GlView::mouseMoveEvent(QMouseEvent* e)
{
    if (!m_dragging)
        return;
    if (!m_moved && (e->pos()-m_press).manhattanLength()<5) return;
    m_moved=true;
    const QPoint d = e->pos() - m_lastPos;
    m_lastPos = e->pos();
    m_yaw   -= d.x() * 0.4f;
    m_pitch += d.y() * 0.3f;
    m_pitch = qBound(-85.0f, m_pitch, 85.0f);
    update();
}

void GlView::mouseReleaseEvent(QMouseEvent* e)
{
    if (e->button() == Qt::LeftButton) {
        if (m_dragging && !m_moved && rect().contains(e->pos()) && m_haveModel) {
            makeCurrent();
            glDisable(GL_DITHER);
            m_picking=true;
            paintGL();
            unsigned char rgba[4]={};
            const auto scale=devicePixelRatioF();
            glReadPixels(int(e->position().x()*scale),int(height()*scale)-1-int(e->position().y()*scale),
                         1,1,GL_RGBA,GL_UNSIGNED_BYTE,rgba);
            m_picking=false;
            paintGL();
            doneCurrent();
            if(rgba[0]>=1 && rgba[0]<=3) emit partClicked(rgba[0]-1);
            else if(rgba[0]==6)emit partClicked(3);
            else if(rgba[0]==0)emit backgroundClicked();
        }
        m_dragging = false;
        setCursor(Qt::OpenHandCursor);
    }
}

void GlView::wheelEvent(QWheelEvent* e)
{
    e->ignore();
}
