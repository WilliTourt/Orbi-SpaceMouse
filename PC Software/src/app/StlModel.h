#pragma once

#include <QString>
#include <QVector3D>

#include <vector>

// 二进制 STL 的加载与预处理。
//
// 只做三件事：解析三角形、把法线补齐、把模型摆成「原点居中、尺寸约 2 个单位」。
// 摆放放在加载阶段一次算完，渲染时直接用同一套 model 矩阵即可，
// 这样跟原来立方体的旋转/相机逻辑完全兼容。
class StlModel
{
public:
    struct Vertex
    {
        float p[3];
        float n[3];
    };

    // 默认模型路径：先看环境变量 ORBI_MODEL
    static QString defaultPath();

    // 失败时 error 里给中文原因，调用方可以静默退回立方体
    bool load(const QString& path, QString* error);

    const std::vector<Vertex>& vertices() const { return m_vertices; }
    int  triangleCount() const { return m_triangles; }
    qint64 loadMs() const { return m_loadMs; }
    float extent() const { return m_extent; }   // 缩放后最大边长（诊断用）

private:
    std::vector<Vertex> m_vertices;
    int    m_triangles = 0;
    qint64 m_loadMs    = 0;
    float  m_extent    = 0.0f;
};
