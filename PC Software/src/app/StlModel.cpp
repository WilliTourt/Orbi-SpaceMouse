#include "StlModel.h"

#include <QElapsedTimer>
#include <QFile>
#include <QtGlobal>

#include <cmath>
#include <cstring>

namespace {

// STL 每个三角形固定 50 字节：法线 3×float + 顶点 3×3×float + 2 字节属性。
// 因为 50 不是 4 的倍数，三角形起始地址不一定对齐，所以逐 float 用 memcpy 读。
inline float readFloat(const char* base, int floatIndex)
{
    float v = 0.0f;
    std::memcpy(&v, base + floatIndex * 4, sizeof(float));
    return v;
}

inline quint32 readU32(const char* p)
{
    quint32 v = 0;
    std::memcpy(&v, p, sizeof(v));
    return v;
}

// CAD 导出的 STL 多半是 Z 朝上，而这里的视图是 Y 朝上。
// 绕 X 轴转 -90°：(x, y, z) -> (x, z, -y)
inline void zUpToYUp(float v[3])
{
    const float y = v[1];
    const float z = v[2];
    v[1] = z;
    v[2] = -y;
}

}  // namespace

QString StlModel::defaultPath()
{
    const QString fromEnv = qEnvironmentVariable("ORBI_MODEL");
    if (!fromEnv.isEmpty())
        return fromEnv;
    return QStringLiteral("C:/Users/WilliTourt/Desktop/Orbi Assemble Part Simplified.STL");
}

bool StlModel::load(const QString& path, QString* error)
{
    auto fail = [error](const QString& why) {
        if (error)
            *error = why;
        return false;
    };

    QElapsedTimer timer;
    timer.start();

    QFile file(path);
    if (!file.exists())
        return fail(QStringLiteral("文件不存在：%1").arg(path));
    if (!file.open(QIODevice::ReadOnly))
        return fail(QStringLiteral("打不开：%1（%2）").arg(path, file.errorString()));

    const qint64 fileSize = file.size();
    if (fileSize < 84)
        return fail(QStringLiteral("文件太小，不是二进制 STL（%1 字节）").arg(fileSize));

    QByteArray blob = file.readAll();
    file.close();

    const quint32 triangles = readU32(blob.constData() + 80);
    const qint64 expected = 84 + qint64(triangles) * 50;
    if (expected != fileSize) {
        return fail(QStringLiteral("尺寸对不上，可能是 ASCII STL 或文件损坏："
                                   "头里写 %1 个三角形（应为 %2 字节），实际 %3 字节")
                        .arg(triangles)
                        .arg(expected)
                        .arg(fileSize));
    }
    if (triangles == 0)
        return fail(QStringLiteral("STL 里没有三角形"));

    // 无索引：每个三角形独立三个顶点
    m_vertices.clear();
    m_vertices.resize(size_t(triangles) * 3);

    const char* data = blob.constData() + 84;

    float lo[3] = { 1e30f,  1e30f,  1e30f};
    float hi[3] = {-1e30f, -1e30f, -1e30f};

    for (quint32 t = 0; t < triangles; ++t) {
        const char* tri = data + qint64(t) * 50;

        float n[3] = {readFloat(tri, 0), readFloat(tri, 1), readFloat(tri, 2)};

        Vertex* dst = &m_vertices[size_t(t) * 3];

        // 三个顶点
        float v[3][3];
        for (int k = 0; k < 3; ++k) {
            v[k][0] = readFloat(tri, 3 + k * 3 + 0);
            v[k][1] = readFloat(tri, 3 + k * 3 + 1);
            v[k][2] = readFloat(tri, 3 + k * 3 + 2);
        }

        // 法线全零的话用两条边叉积补一个
        const float len2 = n[0] * n[0] + n[1] * n[1] + n[2] * n[2];
        if (len2 < 1e-12f) {
            const float e1[3] = {v[1][0] - v[0][0], v[1][1] - v[0][1], v[1][2] - v[0][2]};
            const float e2[3] = {v[2][0] - v[0][0], v[2][1] - v[0][1], v[2][2] - v[0][2]};
            n[0] = e1[1] * e2[2] - e1[2] * e2[1];
            n[1] = e1[2] * e2[0] - e1[0] * e2[2];
            n[2] = e1[0] * e2[1] - e1[1] * e2[0];
            const float l = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
            if (l > 1e-12f) {
                n[0] /= l;
                n[1] /= l;
                n[2] /= l;
            } else {
                n[0] = 0.0f;
                n[1] = 1.0f;
                n[2] = 0.0f;
            }
        }

        zUpToYUp(n);

        for (int k = 0; k < 3; ++k) {
            zUpToYUp(v[k]);

            Vertex& out = dst[k];
            out.p[0] = v[k][0];
            out.p[1] = v[k][1];
            out.p[2] = v[k][2];
            out.n[0] = n[0];
            out.n[1] = n[1];
            out.n[2] = n[2];

            for (int a = 0; a < 3; ++a) {
                if (out.p[a] < lo[a]) lo[a] = out.p[a];
                if (out.p[a] > hi[a]) hi[a] = out.p[a];
            }
        }
    }

    // ---- 居中 + 缩放：让最大边长约等于 2.0，和原来那个立方体（边长 2）一样大 ----
    const float center[3] = {(lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f,
                             (lo[2] + hi[2]) * 0.5f};
    const float ex[3] = {hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]};
    float maxExtent = ex[0];
    if (ex[1] > maxExtent)
        maxExtent = ex[1];
    if (ex[2] > maxExtent)
        maxExtent = ex[2];

    constexpr float kTargetExtent = 2.0f;
    const float scale = (maxExtent > 1e-6f) ? (kTargetExtent / maxExtent) : 1.0f;

    for (Vertex& vt : m_vertices) {
        vt.p[0] = (vt.p[0] - center[0]) * scale;
        vt.p[1] = (vt.p[1] - center[1]) * scale;
        vt.p[2] = (vt.p[2] - center[2]) * scale;
    }

    m_triangles = int(triangles);
    m_extent    = maxExtent * scale;
    m_loadMs    = timer.elapsed();
    return true;
}
