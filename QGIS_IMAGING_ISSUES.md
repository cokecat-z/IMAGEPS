# QGIS 影像显示模块 - 问题记录与功能需求文档

## 注:Qt版本使用:D:\test\OSGeo4W\apps\Qt5, QGIS版本使用:D:\test\OSGeo4W

## 目录
1. [问题记录](#问题记录)
2. [功能需求](#功能需求)
3. [解决方案](#解决方案)
4. [注意事项](#注意事项)

---

## 问题记录

### 问题1：影像颜色呈现异常

**描述**：
- 影像显示颜色与 ArcMap 预期视觉效果不符
- 原始代码对4波段影像错误使用假彩色合成（红=4、绿=3、蓝=2），导致植被呈红色
- 缺少Gamma校正，导致对比度和亮度与ArcMap不一致

**根本原因**：
- 波段顺序设置错误，与ArcMap标准RGB合成（红=1、绿=2、蓝=3）不符
- 缺少Gamma校正（ArcMap默认Gamma值为1.55595）

**解决方案**：
```cpp
// 正确的波段顺序（标准RGB合成，与ArcMap一致）
int redBand = 1;    // 第 1 波段 → 红色通道
int greenBand = 2;  // 第 2 波段 → 绿色通道
int blueBand = 3;   // 第 3 波段 → 蓝色通道

// 设置Gamma校正
renderer->setRedGamma(1.55595);
renderer->setGreenGamma(1.55595);
renderer->setBlueGamma(1.55595);
```

**特殊处理**：
- GF7 和 BWDMUX 格式影像使用假彩色合成（红=4、绿=3、蓝=2）

---

### 问题2：影像加载速度显著下降

**描述**：
- 加载多光谱影像时性能降低多倍
- 每次加载都对每个波段调用 `bandStatistics()`，触发全图统计计算

**根本原因**：
- 对每个波段重复调用统计函数，导致性能下降

**解决方案**：
- 优化统计数据获取方式，只请求必要的统计值（Min/Max）
- 减少不必要的计算和对象创建

---

### 问题3：NoData值透明显示问题

**描述**：
- 影像边缘区域（NoData值）显示为黑色而不是透明
- 黑边问题持续存在

**根本原因**：
- 部分影像的边缘区域使用黑色（0,0,0）而不是标准NoData值
- 单波段NoData设置可能不足以处理多波段影像

**解决方案**：
```cpp
// 设置单波段NoData值透明
QVector<QgsRasterTransparency::TransparentSingleValuePixel> singleValuePixels;
for (int i = 1; i <= bandCount; ++i) {
    double noDataValue = provider->sourceNoDataValue(i);
    if (noDataValue != std::numeric_limits<double>::max()) {
        // opacity参数范围：0.0（完全透明）到 1.0（完全不透明）
        QgsRasterTransparency::TransparentSingleValuePixel pixel(noDataValue, noDataValue, 0.0);
        singleValuePixels.append(pixel);
    }
}
if (!singleValuePixels.isEmpty()) {
    transparency->setTransparentSingleValuePixelList(singleValuePixels);
}

// 使用三波段透明处理黑色像素（处理黑边）
// 将RGB值为(0,0,0)的像素设置为完全透明
QVector<QgsRasterTransparency::TransparentThreeValuePixel> threeValuePixels;
QgsRasterTransparency::TransparentThreeValuePixel blackPixel(0.0, 0.0, 0.0, 0.0);
threeValuePixels.append(blackPixel);
transparency->setTransparentThreeValuePixelList(threeValuePixels);

// 设置图层混合模式
layer->setBlendMode(QPainter::CompositionMode_SourceOver);
```

**重要说明**：
1. **opacity参数范围是0.0到1.0**，其中：
   - `0.0` 表示完全透明
   - `1.0` 表示完全不透明
   - **错误用法**：使用 `opacity = 100`（这是错误的！）
2. 当前QGIS LTR版本不支持 `TransparentGradientPixel`，因此使用 `TransparentThreeValuePixel` 替代
3. 画布背景色必须设置为白色 `QColor(255, 255, 255)`，才能正确显示透明效果
4. 单波段渲染器也需要设置透明度处理（使用 `TransparentSingleValuePixel`）

**状态**：已修复

---

### 问题6：查看影像时概率性崩溃

**描述**：
- 在界面中点击"查看影像"按钮时，会有概率在 `IMAGEPS.cpp` 第17787行附近崩溃
- 崩溃发生在进度对话框清理代码中

**根本原因**：
1. **成员变量未初始化**：`m_imageLoadingProgressDialog` 在构造函数中没有初始化为 `nullptr`，导致第一次调用时可能包含随机垃圾值
2. **信号断开不彻底**：使用 `disconnect(..., nullptr)` 无法正确断开 lambda 连接
3. **Qt父子机制冲突**：`QProgressDialog` 创建时指定了父对象 `this`，Qt父子机制和手动 `deleteLater()` 可能导致重复删除

**解决方案**：

**1. 在构造函数初始化列表中初始化指针**：
```cpp
IMAGEPS::IMAGEPS(QWidget* parent)
    : QMainWindow(parent)
    , m_imageLoadingProgressDialog(nullptr)
```

**2. 优化清理逻辑**：
```cpp
if (m_imageLoadingProgressDialog) {
    QProgressDialog* oldDialog = m_imageLoadingProgressDialog;
    m_imageLoadingProgressDialog = nullptr;
    disconnect(ui.openGLWidget, nullptr, this, nullptr);
    oldDialog->setParent(nullptr);
    oldDialog->deleteLater();
}
```

**3. 创建对话框时不指定父对象**：
```cpp
m_imageLoadingProgressDialog = new QProgressDialog("正在加载影像...", "取消", 0, 100);
```

**状态**：已修复

---

### 问题4：影像加载时界面卡顿无响应

**描述**：
- 用户点击"查看影像"按钮后，界面立即切换到影像显示标签页
- 但影像长时间无法显示，界面处于无响应状态
- 缺少加载进度反馈，用户无法感知系统正在工作

**根本原因**：
- `GDALBuildOverviews()` 在主线程中同步执行，长时间阻塞UI事件循环
- 虽然声明了 `QFutureWatcher`，但未实际使用
- 加载过程中没有任何进度反馈

**解决方案**：

**1. QgsMapCanvasWidget.h - 添加进度信号**：
```cpp
signals:
    void loadingProgress(int percent, const QString& message);
    void loadingStarted(const QString& message);
    void loadingFinished(bool success, const QString& message);
```

**2. QgsMapCanvasWidget.cpp - 添加进度反馈**：
```cpp
// 在关键阶段发出进度信号
emit loadingProgress(5, QStringLiteral("初始化GDAL..."));
emit loadingProgress(10, QStringLiteral("检查金字塔文件..."));
emit loadingProgress(15, QStringLiteral("开始构建金字塔..."));
emit loadingProgress(70, QStringLiteral("创建栅格图层..."));
emit loadingProgress(95, QStringLiteral("刷新画布..."));
```

**3. IMAGEPS.cpp - 显示进度对话框**：
```cpp
void IMAGEPS::on_actionOpenImageShow(QString filenamePATH)
{
    // 立即切换标签页
    ui.tabWidget->setCurrentIndex(1);
    
    // 创建进度对话框
    m_imageLoadingProgressDialog = new QProgressDialog(...);
    m_imageLoadingProgressDialog->show();
    
    // 连接进度信号
    connect(ui.openGLWidget, &QgsMapCanvasWidget::loadingProgress, 
            this, [this](int percent, const QString& msg) {
        m_imageLoadingProgressDialog->setValue(percent);
        m_imageLoadingProgressDialog->setLabelText(msg);
        QCoreApplication::processEvents();
    });
    
    // 开始异步加载
    ui.openGLWidget->loadImageWithOverviewCheck(filenamePATH);
}
```

**状态**：已修复

---

### 问题5：`on_actionOpenImageShow` 函数重复调用问题

**描述**：
- 在表格控件中选中整行时，会选中该行的所有单元格
- 原代码在遍历选中项时，同一行的第一列值会被重复添加到列表中
- 导致 `on_actionOpenImageShow(filenamePATH)` 函数被同一影像路径多次调用

**根本原因**：
- 使用 `QStringList` 存储文件名，没有去重机制
- 遍历所有选中单元格时，每行被多次处理

**解决方案**：
- 将 `QStringList firstColumnValues` 替换为 `QSet<QString> firstColumnValues`
- 将 `.append()` 方法替换为 `.insert()` 方法，利用 `QSet` 的自动去重特性
- 在多个表格控件的"查看影像"、"卸载影像"等功能中应用此修复

**修改的代码位置**：
- `ui.sateImageDataList_TableW` 的"查看影像"、"卸载影像"、"设置纠正成果属性信息"操作
- `ui.PyramidDataList_TableW` 的"查看影像"、"卸载影像"操作
- `ui.imageInterList_TableW` 的"查看影像"操作
- `ui.AbsPositPrecCheckDataList_TableW` 的"查看影像"操作
- `ui.VectorfileDataList_TableW` 的"卸载矢量"操作
- `ui.CloudDetectionDataList_TableW` 的"查看影像"、"卸载影像"操作
- `unloadImages()` 和 `viewImages()` 通用函数

**状态**：已修复

---

### 问题8：QtVS Tools Designer打开UI文件崩溃

**描述**：
- 在Visual Studio中使用QtVS Tools打开项目的UI文件时，VS会自动崩溃
- 报错提示"无法打开文件"
- 工程编译不通过

**根本原因**：
- QtVS Tools在打开UI文件时，会启动Qt Designer进程解析关联的头文件，以获取自定义Widget的类型信息
- `QgsMapCanvasWidget.h`直接包含了QGIS头文件（如`qgis.h`、`qgsmapcanvas.h`等）
- `ImageInfoShow.h`、`MeasurementareaShow.h`、`GLDisplayWidget.h`、`SatelliteViewer.h`直接包含了GDAL头文件
- QGIS和GDAL头文件需要相应的运行时环境支持，但Designer进程是独立的Qt应用，没有加载这些依赖库和环境变量
- 导致Designer解析头文件时发生崩溃

**工作流程示意**：
```
打开UI文件 → QtVS Tools启动Designer → Designer解析头文件(IMAGEPS.h)
         → 包含QgsMapCanvasWidget.h → 遇到QGIS/GDAL头文件 → 缺少运行时环境 → 崩溃
```

**解决方案**：
1. 将QGIS头文件从头文件(.h)移到源文件(.cpp)中，在头文件中使用前向声明
2. 将GDAL头文件从被UI引用的头文件移到源文件中
3. 设置注册表让Designer以独立进程模式运行

**修改文件清单**：

| 文件 | 修改内容 |
|------|----------|
| QgsMapCanvasWidget.h | 移除QGIS和GDAL头文件，添加31个前向声明 |
| QgsMapCanvasWidget.cpp | 添加完整的QGIS和GDAL头文件包含 |
| ImageInfoShow.h | 移除GDAL头文件，添加2个前向声明 |
| ImageInfoShow.cpp | 添加完整的GDAL头文件包含 |
| MeasurementareaShow.h | 移除GDAL头文件，添加2个前向声明 |
| MeasurementareaShow.cpp | 添加完整的GDAL头文件包含 |
| GLDisplayWidget.h | 移除GDAL头文件，添加2个前向声明，修改dataType类型 |
| GLDisplayWidget.cpp | 添加完整的GDAL头文件包含 |
| SatelliteViewer.h | 移除未使用的GDAL头文件 |
| SatelliteViewer.cpp | 添加GDAL头文件包含 |

**修改前 - QgsMapCanvasWidget.h**：
```cpp
// QGIS headers - 直接包含会导致Designer崩溃
#include <qgis.h>
#include <qgsmapcanvas.h>
#include <qgsrasterlayer.h>
#include <qgslayertree.h>
// ... 更多QGIS头文件
```

**修改后 - QgsMapCanvasWidget.h**：
```cpp
// QGIS classes - 使用前向声明，避免Designer解析
class QgsMapCanvas;
class QgsRasterLayer;
class QgsVectorLayer;
class QgsLayerTree;
class QgsLayerTreeModel;
class QgsLayerTreeLayer;
class QgsMapToolPan;
class QgsMapToolZoom;
class QgsProject;
class QgsCoordinateReferenceSystem;
class QgsCoordinateTransform;
class QgsRasterDataProvider;
class QgsRasterRenderer;
class QgsSingleBandGrayRenderer;
class QgsMultiBandColorRenderer;
class QgsContrastEnhancement;
class QgsRasterTransparency;
class QgsRectangle;
class QgsFeature;
class QgsGeometry;
class QgsSymbol;
class QgsRenderer;
class QgsMarkerSymbol;
class QgsLineSymbol;
class QgsFillSymbol;
class QgsSingleSymbolRenderer;
class QgsMapLayer;
```

**修改 - QgsMapCanvasWidget.cpp**：
```cpp
// 在源文件开头添加完整的QGIS头文件包含
#include <qgis.h>
#include <qgsmapcanvas.h>
#include <qgsrasterlayer.h>
#include <qgsmaptoolpan.h>
#include <qgsmaptoolzoom.h>
#include <qgsrasterdataprovider.h>
#include <qgsrasterrenderer.h>
#include <qgssinglebandgrayrenderer.h>
#include <qgsmultibandcolorrenderer.h>
#include <qgscontrastenhancement.h>
#include <qgsrastertransparency.h>
#include <qgsrectangle.h>
#include <qgsvectorlayer.h>
#include <qgsfeature.h>
#include <qgsgeometry.h>
#include <qgssymbol.h>
#include <qgsrenderer.h>
#include <qgslayertree.h>
#include <qgslayertreemodel.h>
#include <qgslayertreelayer.h>
#include <qgsproject.h>
#include <qgscoordinatereferencesystem.h>
#include <qgscoordinatetransform.h>
#include <qgsmarkersymbol.h>
#include <qgslinesymbol.h>
#include <qgsfillsymbol.h>
#include <qgssinglesymbolrenderer.h>
```

**注意事项**：
1. 前向声明只能用于指针类型和引用类型，不能用于值类型
2. 类的成员函数定义必须在源文件中，因为头文件中只有前向声明
3. 如果需要在头文件中使用类的完整定义（如继承），需要保持该头文件包含

**第二阶段修复 - 构造函数运行时检测**：

前向声明只解决了编译期头文件解析问题，但Designer打开UI文件时会实例化自定义Widget，此时构造函数中调用QGIS/GDAL初始化代码会导致运行时崩溃。需要在构造函数中检测是否在Qt Designer中运行。

**检测原理**：
```
Qt Designer进程的可执行文件路径包含 "designer"
通过 QCoreApplication::applicationFilePath() 判断当前运行环境
（比 applicationName() 更可靠，因为QtVS Tools启动的Designer进程名可能不是"designer"）
```

**修改示例 - QgsMapCanvasWidget.cpp**：
```cpp
QgsMapCanvasWidget::QgsMapCanvasWidget(QWidget* parent)
    : QWidget(parent)
    // ... 成员初始化 ...
{
    setAutoFillBackground(true);
    QPalette palette = this->palette();
    palette.setColor(QPalette::Window, Qt::white);
    this->setPalette(palette);

    // 在Qt Designer中不初始化QGIS组件
    if (!QCoreApplication::applicationFilePath().contains("designer", Qt::CaseInsensitive)) {
        initCanvas();  // 创建QgsMapCanvas等QGIS对象
    }
}
```

**修改示例 - ImageInfoShow.cpp**：
```cpp
ImageInfoShow::ImageInfoShow(QWidget* parent)
    : QCustomPlot(parent)
{
    m_imagePS = nullptr;

    // 在Qt Designer中不初始化GDAL/PROJ
    if (!QCoreApplication::applicationFilePath().contains("designer", Qt::CaseInsensitive)) {
        GDALAllRegister();
        PJ_CONTEXT* ctx = proj_context_create();
        // ... PROJ初始化 ...
    }
}
```

**第二阶段修改文件清单**：

| 文件 | 修改内容 |
|------|----------|
| QgsMapCanvasWidget.cpp | 构造函数中检测Designer，跳过initCanvas() |
| ImageInfoShow.cpp | 构造函数中检测Designer，跳过GDAL/PROJ初始化 |
| MeasurementareaShow.cpp | 构造函数中检测Designer，跳过GDAL/PROJ初始化 |
| GLDisplayWidget.cpp | 构造函数中检测Designer，跳过GDAL初始化 |
| SatelliteViewer.cpp | 构造函数中检测Designer，跳过GDAL初始化 |

**工作流程示意（修复后）**：
```
打开UI文件 → QtVS Tools启动Designer → Designer解析头文件(前向声明，安全)
         → 实例化自定义Widget → 构造函数通过applicationFilePath检测到"designer"进程
         → 跳过QGIS/GDAL初始化 → Designer正常显示占位Widget
```

**状态**：已修复

---

### 问题7：智能镶嵌文件路径不存在问题

**描述**：
- 在执行智能镶嵌功能时，`SmartMosaicFilePath` 中的文件路径可能不存在
- 原因可能是原始文件被删除、移动或格式转换（如从 .pix 转为 .tif）
- 直接传入不存在的路径会导致后续处理失败

**根本原因**：
- 文件路径列表在保存后，实际文件可能发生变化
- 缺少文件存在性检查和同名文件查找机制

**解决方案**：
在调用 `SmartMosaic` 函数前，添加文件存在性检查逻辑：
1. 遍历 `SmartMosaicFilePath` 中的每个路径
2. 检查文件是否存在
3. 如果不存在，获取文件所在目录和基础文件名（不含扩展名）
4. 在该目录下查找同名的 .tif/.tiff/.img 文件（不区分大小写）
5. 如果找到则替换原路径，如果找不到则记录警告日志

**实现代码**：
```cpp
// 检查文件是否存在，如果不存在则查找同名的tif/img文件
for (int i = 0; i < SmartMosaicFilePath.size(); ++i)
{
    QString& filePath = SmartMosaicFilePath[i];
    QFileInfo fileInfo(filePath);

    if (!fileInfo.exists())
    {
        QString dirPath = fileInfo.absolutePath();
        QString baseName = fileInfo.completeBaseName();
        QDir dir(dirPath);

        // 查找同名的tif/img文件
        QStringList filters;
        filters << baseName + ".tif" << baseName + ".TIF"
                << baseName + ".tiff" << baseName + ".TIFF"
                << baseName + ".img" << baseName + ".IMG";

        QStringList foundFiles = dir.entryList(filters, QDir::Files | QDir::NoDotAndDotDot);

        if (!foundFiles.isEmpty())
        {
            // 找到同名文件，替换路径
            QString newPath = dir.absoluteFilePath(foundFiles.first());
            SmartMosaicFilePath[i] = newPath;
            PROJECT_LOG_INFO(this->CurrentConfig,
                QString::fromLocal8Bit("智能镶嵌: 文件不存在，已替换为同名文件: %1 -> %2")
                .arg(filePath).arg(newPath));
        }
        else
        {
            // 未找到同名文件，记录警告
            PROJECT_LOG_WARNING(this->CurrentConfig,
                QString::fromLocal8Bit("智能镶嵌: 文件不存在且未找到同名tif/img文件: %1")
                .arg(filePath));
        }
    }
}
```

**修改位置**：
- `IMAGEPS.cpp` 第7498-7537行：`SmartMosaicactionSlot()` 函数
- `IMAGEPS.cpp` 第13295-13334行：树形菜单"智能镶嵌"节点处理

**状态**：已修复

---

### 问题9：`filterImageFiles` 函数在多景混合加载时RPC过滤失效

**描述**：
- 当一个文件夹中有多景影像，有的有RPC/RPB对应文件，有的没有
- 当 `title` 不为空时，没有对应RPC文件的影像不应该被加入文件列表
- **Bug现象**：加载多景混合影像时，无论有无RPC文件，全部被加载进去
- **例外**：单独加载无RPC的影像时，过滤正常（返回空列表）

**根本原因**：

函数执行流程有两个阶段：
1. **Phase 1（粗过滤）**：检查整个列表中是否 **至少有一个** 文件有RPC → 有则继续，无则返回空
2. **Phase 2（逐文件处理）**：按目录分组处理
   - **Step 2.1**：找出带RPC的 `.til` 文件
   - **Step 2.2**：若有有效 `.til` 文件 → 只添加与之同名的图像（RPC过滤正确）
   - **Step 2.3（else分支）**：若无有效 `.til` 文件 → **添加所有支持的图像文件（不做RPC过滤！）**

关键漏洞在 **Step 2.3**：当输入列表中只有 `.tif`/`.img` 等图像文件（不含 `.til` 文件）时：
- Step 2.1 找不到 `.til` 文件 → `validTilFiles` 为空
- 落入 `else` 分支 → 所有图像文件直接添加，不做RPC检查

```mermaid
flowchart TD
    A[输入: imageA.tif有RPC\nimageB.tif无RPC] --> B[Phase 1: 至少一个有RPC?]
    B -->|imageA有RPC→通过| C[Phase 2: 按目录分组]
    C --> D[Step 2.1: 找.til文件]
    D -->|无.til文件| E[validTilFiles为空]
    E --> F[Step 2.3: else分支\n添加全部图像 ❌]
    F --> G[imageA ✅ + imageB ❌本该过滤掉]
```

**解决方案**：

**重构思路**：消除Phase 1与Step 2.3之间的代码冗余。

原先Phase 1只检查"有没有至少一个"（找到就break），Step 2.3又得重新遍历文件系统查RPC，同一件事做了两遍。

重构后：
1. **Phase 1** 改为**完整扫描**所有文件的RPC状态，缓存到 `QSet<QString> filesWithRpc`
2. **Phase 2 Step 2.3** 直接查缓存（O(1)），不再访问文件系统

```mermaid
flowchart TD
    subgraph 重构前
        A1[Phase 1: 遍历查RPC\n找到一个就break] --> A2[Phase 2 Step 2.3:\n又遍历文件系统查RPC\n重复❗]
    end
    
    subgraph 重构后
        B1[Phase 1: 完整扫描所有文件\n缓存到 filesWithRpc] --> B2[Phase 2 Step 2.3:\n查缓存 O1\n不访问文件系统 ✅]
    end
```

**代码变化**：

```cpp
// --- 重构前 Phase 1 ---
bool hasAtLeastOneRpc = false;  // 只关心"有没有"
// ...检查RPC...
if (hasRpc) {
    hasAtLeastOneRpc = true;
    break;  // 找到一个就停，信息不完整
}

// --- 重构后 Phase 1 ---
QSet<QString> filesWithRpc;  // 缓存所有有RPC的文件路径
// ...检查RPC...
if (hasRpc) {
    filesWithRpc.insert(filePath);  // 完整收集
}

// --- 重构前 Step 2.3 ---
if (isSupportedImage) {
    // 重新访问文件系统查RPC ❌
    bool hasRpc = false;
    for (const QString& rpcExt : m_rpcFileExtensions) { ... }
    if (!hasRpc) continue;
    finalImagePaths.append(fileInfo.absoluteFilePath());
}

// --- 重构后 Step 2.3 ---
if (isSupportedImage) {
    // 直接查缓存 O(1) ✅
    if (!title.isEmpty() && !filesWithRpc.contains(fileInfo.absoluteFilePath())) {
        continue;
    }
    finalImagePaths.append(fileInfo.absoluteFilePath());
}
```

**修改文件**：
- `IMAGEPS.cpp`：`filterImageFiles()` 函数
  - Phase 1（原第13876-13905行）：用 `QSet<QString> filesWithRpc` 替换 `bool hasAtLeastOneRpc`
  - Step 2.3（原第14024-14037行）：用 `filesWithRpc.contains()` 替换文件系统遍历

**测试场景**：

| 场景 | 输入 | title | 预期结果 |
|------|------|-------|----------|
| 混合加载 | imageA.tif(有RPC) + imageB.tif(无RPC) | "卫星影像数据" | 仅添加imageA |
| 单独无RPC | imageB.tif(无RPC) | "卫星影像数据" | 返回空（Phase 1过滤） |
| 单独有RPC | imageA.tif(有RPC) | "卫星影像数据" | 添加imageA |
| 全部有RPC | imageA.tif(有RPC) + imageC.tif(有RPC) | "卫星影像数据" | 全部添加 |
| title为空 | imageA.tif + imageB.tif | 空 | 全部添加（不进行RPC过滤） |
| 有.til文件场景 | imageA.tif + imageA.til(有RPC) + imageB.tif | "卫星影像数据" | 仅添加imageA（走Step 2.2） |

**状态**：已修复

---

## 功能需求

### 需求1：实现 ArcMap 风格的百分比截断拉伸

**ArcMap 默认设置**：
- 拉伸类型：百分比截断
- 最小值截断：0.25%
- 最大值截断：0.25%

**实现代码**：
```cpp
double range = maxValue - minValue;
double lowerValue = minValue + range * 0.0025;  // 底部截断 0.25%
double upperValue = maxValue - range * 0.0025;  // 顶部截断 0.25%
ce->setMinimumValue(lowerValue);
ce->setMaximumValue(upperValue);
```

---

### 需求2：设置 NoData 值为无颜色

**ArcMap 设置**：
- "将 NoData 显示为" 设置为透明/无颜色

**实现代码**：
```cpp
double noDataValue = provider->sourceNoDataValue(1);
if (noDataValue != std::numeric_limits<double>::max()) {
    renderer->setNoDataValue(noDataValue);
}
```

---

### 需求3：Gamma 校正（待实现）

**ArcMap 默认设置**：
- Gamma 值：1.55595（对所有通道）

**当前状态**：
- 当前使用的QGIS LTR版本（D:\test\OSGeo4W）不支持 `setGamma()` 方法
- `QgsSingleBandGrayRenderer` 和 `QgsMultiBandColorRenderer` 没有Gamma校正API
- 需要升级到更新的QGIS版本或使用自定义渲染逻辑实现Gamma校正

**替代方案**：
- 使用百分比截断拉伸（0.25%）来调整对比度
- 通过对比度增强算法模拟部分 Gamma 效果

---

### 需求 4：图层切换功能（已实现）

**功能描述**：
- 在 tab_16（影像显示标签页）中添加图层切换工具栏
- 支持影像和矢量图层之间的快速切换
- 提供图层显示/隐藏控制
- 支持调整图层叠放顺序

**UI 组件**：
- **影像在上按钮**：将影像图层置于顶层
- **矢量在上按钮**：将矢量图层置于顶层
- **图层选择下拉框**：显示所有可用图层及其可见性状态
- **显示/隐藏按钮**：切换选中图层的可见性

**实现细节**：
- 利用 `QgsMapCanvasWidget` 已有的图层管理接口
- 在影像/矢量加载成功后自动更新图层下拉框
- 使用 `setLayerOrder()` 控制图层叠放顺序
- 使用 `switchToLayer()` 切换到指定图层
- 使用 `toggleLayerVisibility()` 切换图层可见性
- 使用 `getAllLayerStatus()` 获取所有图层状态

**测试场景**：
| 操作 | 预期结果 |
|------|----------|
| 加载影像后 | 图层下拉框显示影像图层 |
| 加载矢量后 | 图层下拉框显示影像和矢量图层 |
| 点击"影像在上" | 影像图层覆盖在矢量图层之上 |
| 点击"矢量在上" | 矢量图层覆盖在影像图层之上 |
| 选择图层并点击"显示/隐藏" | 图层可见性切换，下拉框文本更新 |

---

## 解决方案汇总

### 关键修改文件

| 文件 | 修改内容 |
|------|----------|
| `QgsMapCanvasWidget.cpp` | 修复波段顺序、实现百分比截断拉伸、设置 NoData |
| `QgsMapCanvasWidget.h` | 添加必要的头文件包含 |

### 核心函数

**`configureRasterRenderer()`** - 配置栅格渲染器：
1. 根据波段数量选择渲染器类型
2. 设置正确的波段顺序（红=3、绿=2、蓝=1）

---

## 授权加密模块 - 功能设计与实现

### 功能描述

新增软件授权加密功能，保护软件不被未授权使用：
- **机器码绑定**：将授权码绑定到特定电脑硬件信息，无法在其他电脑使用
- **限时授权**：授权码包含有效期，过期后需要重新获取授权
- **启动验证**：软件启动时自动检查授权状态，未授权/已过期则弹出激活窗口
- **功能验证**：保留原有的硬件狗验证系统作为二级保护

### 架构设计

```mermaid
flowchart TD
    subgraph 授权文件存储
        F1[license.lic<br/>Base64编码加密授权码]
    end

    subgraph 授权验证流程
        A[软件启动] --> B[LicenseManager<br/>checkLicenseStatus]
        B --> C{license.lic是否存在<br/>且内容有效}
        C -->|是| D{当前日期<br/>&lt;= 过期日期}
        D -->|是| E[授权通过 ✅]
        D -->|否| F[已过期]
        C -->|否| F
        F --> G[弹出LicenseDialog]
        G --> H[用户输入授权码]
        H --> I[LicenseManager<br/>activateLicense]
        I --> J{验证签名<br/>+<br/>机器码匹配<br/>+<br/>有效期}
        J -->|成功| K[写入license.lic]
        K --> E
        J -->|失败| L[显示错误提示]
        L --> H
    end

    subgraph 开发者工具
        M[用户机器码] --> N[generateLicenseKey]
        O[有效天数] --> N
        N --> P[生成授权码]
    end
```

### 授权码格式

**明文结构**：`机器码前缀(12位):过期日期(yyyyMMdd):HMAC签名(20位)`

**加密流程**：
```mermaid
flowchart LR
    A[明文数据] --> B[XOR加密<br/>64字节密钥]
    B --> C[字节置换<br/>每隔一位交换]
    C --> D[Base64编码]
    D --> E[最终授权码]
```

**验证流程**（逆向）：
```mermaid
flowchart LR
    A[授权码] --> B[Base64解码]
    B --> C[逆字节置换]
    C --> D[XOR解密<br/>64字节密钥]
    D --> E[解析明文]
    E --> F[验证HMAC签名]
    F --> G[验证机器码前缀]
    G --> H[验证有效期]
```

### 新增文件

| 文件 | 说明 | 关键类/函数 |
|------|------|-------------|
| `LicenseManager.h/cpp` | 授权管理核心 | `generateMachineCode()`, `activateLicense()`, `validateLicenseKey()`, `generateLicenseKey()` |
| `LicenseDialog.h/cpp` | 授权激活对话框 | `LicenseDialog` 类（QDialog子类） |

### 修改文件

| 文件 | 修改内容 |
|------|----------|
| `main.cpp` | 启动时调用 `LicenseManager::checkLicenseStatus()`，未授权弹出 `LicenseDialog` |
| `IMAGEPS.vcxproj` | 添加4个新文件到编译项 |

### 核心算法

**1. 机器码生成** (`generateMachineCode()`)：
- 采集：MAC地址 + C盘卷序列号 + 计算机名 + 用户名
- SHA-256 哈希 → 取16位十六进制 → 格式为 `XXXX-XXXX-XXXX-XXXX`

**2. HMAC 签名** (`calculateHMAC()`)：
- 使用三段式密钥组合：`IMAGEPS` + `@2026_Secure` + `Key!For_License`
- SHA-256 哈希后作为 HMAC 密钥
- 标准 HMAC 算法：`H(key XOR opad || H(key XOR ipad || message))`
- 取前 20 位十六进制作为签名

**3. XOR 加解密** (`encryptData()` / `decryptData()`)：
- 使用 64 字节扩展密钥
- 两轮操作：XOR 加密 + 字节置换
- 解密时逆向操作

### 密钥管理

```cpp
// 三段式密钥（运行时组合，增加逆向难度）
#define SECRET_KEY_PART1 "IMAGEPS"
#define SECRET_KEY_PART2 "@2026_Secure"
#define SECRET_KEY_PART3 "Key!For_License"

// XOR 密钥
#define XOR_KEY_PART1 "ImagePS"
#define XOR_KEY_PART2 "XorEncr"
#define XOR_KEY_PART3 "yptKey#"
```

### 授权码生成示例（开发者使用）

```cpp
// 在单独的控制台程序中调用：
QString machineCode = "A1B2-C3D4-E5F6-A7B8";
QString licenseKey = LicenseManager::generateLicenseKey(machineCode, 365);
// 生成的授权码可提供给用户激活
```

### 测试场景

| 场景 | 操作 | 预期结果 |
|------|------|----------|
| 首次启动（无授权文件） | 启动软件 | 弹出授权激活对话框 |
| 输入错误授权码 | 输入无效字符串 | 显示"授权码无效"错误提示 |
| 输入其他机器码的授权码 | 输入非本机的授权码 | 显示"机器码不匹配"错误提示 |
| 输入已过期的授权码 | 输入过期授权码 | 显示过期错误 |
| 输入正确的授权码 | 输入有效授权码 | 激活成功，自动进入软件主界面 |
| 再次启动（已授权） | 启动软件 | 直接进入主界面，跳过激活对话框 |
| 授权过期后启动 | 启动软件 | 弹出授权对话框，要求重新激活 |
| 删除授权文件 | 删除 license.lic | 弹出授权对话框，要求激活 |

### 安全考虑

1. **密钥分段存储**：密钥拆分为3段，在内存中组合，增加静态分析难度
2. **双重加密**：XOR + 字节置换 + Base64 三层处理
3. **HMAC 防篡改**：使用 HMAC-SHA256 确保授权码内容不可伪造
4. **硬件绑定**：授权码与机器码绑定，防止授权码被复制到其他电脑使用
5. **保留硬件狗**：原有的硬件狗验证系统作为二级保护，未受影响

## 注意事项

### API 兼容性警告

1. **QGIS 版本差异**：
   - `QgsSingleBandGrayRenderer` 和 `QgsMultiBandColorRenderer` 支持 `setGamma()` 方法
   - `QgsRasterTransparency` 结构体成员名称可能因版本而异

2. **避免的错误**：
   - 不要使用 `setNoDataColor()` 方法（不存在）
   - 不要使用 `setNoDataValue()` 方法（不存在）
   - 不要使用 `QList` 作为透明像素列表（应使用 `QVector`）

### 性能优化建议

1. **统计数据缓存**：
   - 避免重复调用 `bandStatistics()`
   - 考虑缓存统计结果供后续使用

2. **金字塔文件**：
   - 确保影像有金字塔文件（.ovr）以提升加载性能
   - 在加载前检查并提示用户创建金字塔

### 测试用例

| 测试场景 | 预期结果 |
|----------|----------|
| 加载16位4波段多光谱影像 | 颜色与ArcMap一致，植被呈绿色（标准RGB合成） |
| 加载16位3波段影像 | 颜色与ArcMap一致 |
| 加载8位4波段影像 | 颜色与ArcMap一致 |
| 加载8位3波段影像 | 颜色与ArcMap一致 |
| 加载灰度图 | 对比度与ArcMap一致，Gamma=1.55595 |
| 加载 GF7 格式影像 | 使用假彩色合成（红=4、绿=3、蓝=2），植被呈红色 |
| 影像边缘区域 | NoData 值显示为透明 |
| 加载大文件（600MB+） | 加载时间<10秒，不阻塞UI |

---

## 修改历史

| 日期 | 修改内容 | 作者 |
|------|----------|------|
| 2026-05-18 | 修复波段顺序、实现百分比截断、设置 NoData | System |
| 2026-05-19 | 修正波段顺序为标准RGB（红=1、绿=2、蓝=3）、添加Gamma校正（1.55595） | System |
| 2026-05-20 | **修复黑边问题**：修正`opacity`参数错误（从100改为0.0），为单波段渲染器添加透明度设置 | System |
| 2026-05-20 | **优化影像加载体验**：添加进度信号机制，在`QgsMapCanvasWidget`中实现加载进度反馈，在`IMAGEPS`中显示进度对话框，避免界面无响应 | System |
| 2026-05-20 | **修复进度条重复弹出与崩溃问题**：添加`Qt::UniqueConnection`标志防止信号重复连接，在删除对话框前先断开信号连接，使用`deleteLater()`替代`delete`确保安全删除 | System |
| 2026-05-21 | **添加 ShpFilteringDataList_TableW 右键菜单功能**：实现加载矢量(文件)、加载矢量(文件夹)、卸载矢量、查看矢量功能 | System |
| 2026-05-21 | **添加矢量数据列表视图功能**：在视图菜单中添加矢量数据列表视图，为 ShpDataList_TableW 设置表格属性（选择行为、编辑触发器、选择模式、拉伸最后一列） | System |
| 2026-05-22 | **集成矢量数据查看功能**：扩展`QgsMapCanvasWidget`支持矢量图层加载、渲染、坐标转换、显示控制（可见性/透明度）、图层顺序控制等功能 | System |
| 2026-05-23 | **实现统一的矢量查看体验**：创建`on_actionOpenVectorShow`函数，与`on_actionOpenImageShow`保持一致的界面交互逻辑 | System |
| 2026-05-23 | **实现图层切换功能模块**：添加图层信息查询、图层切换、可见性控制等接口 | System |
| 2026-05-24 | **修复查看影像概率性崩溃问题**：1)在构造函数中初始化`m_imageLoadingProgressDialog`为`nullptr`；2)优化清理逻辑，使用`disconnect(ui.openGLWidget, nullptr, this, nullptr)`断开所有信号；3)创建`QProgressDialog`时不指定父对象，避免Qt父子机制冲突 | System |
| 2026-05-25 | **添加 ShpDataList_TableW 保存和读取逻辑**：在工程加载时调用`loadImageData(ui.ShpDataList_TableW, ShpFilteringFilePath, "ShpDataList.xml")`，在工程保存时调用`writeImageXml(ui.ShpDataList_TableW, ShpFilteringFilePath, "ShpDataList.xml")`，实现与其他表格一致的保存和读取功能 | System |
| 2026-05-26 | **在 tab_16 中添加图层切换功能**：1) 在 UI 中添加图层切换工具栏（包含"影像在上"、"矢量在上"按钮，图层选择下拉框，"显示/隐藏"按钮）；2) 实现`onRasterOnTop()`、`onVectorOnTop()`、`onLayerSwitchComboChanged()`、`onToggleLayerVisibility()`、`updateLayerSwitchCombo()`、`extractLayerName()`、`getFullLayerName()` 槽函数；3) 在影像/矢量加载成功后自动更新图层下拉框；4) 利用 QgsMapCanvasWidget 已有的`setLayerOrder()`、`switchToLayer()`、`toggleLayerVisibility()`、`getAllLayerStatus()` 接口实现图层管理功能 | System |
| 2026-05-27 | **修复图层切换功能的同名图层问题**：1) 修改`switchToLayer()`和`toggleLayerVisibility()`支持带类型前缀的图层名称（如"[影像] xxx"、"[矢量] xxx"），确保同名影像和矢量图层能正确区分；2) 修改`updateLayerSwitchCombo()`使用完整图层标识（类型+名称）来恢复选中状态 | System |
| 2026-05-27 | **添加矢量图层颜色区分功能**：1) 在 QgsMapCanvasWidget 中添加`m_vectorLayerColorIndex`成员变量；2) 修改`configureVectorRenderer()`使用8种预定义颜色循环分配给不同矢量图层；3) 在`addVectorLayer()`中添加颜色索引递增逻辑，确保每个新加载的矢量图层都有不同颜色 | System |
| 2026-05-28 | **添加影像图层隐藏和视角切换功能**：1) 在 QgsMapCanvasWidget 中添加`m_rasterLayerVisible`成员变量；2) 修改`getAllLayerStatus()`返回影像图层可见性；3) 修改`updateMapCanvasLayers()`支持影像图层隐藏；4) 修改`toggleLayerVisibility()`支持影像图层可见性切换；5) 修改`switchToLayer()`对影像图层也设置视图范围 | System |
| 2026-07-08 | **修复QtVS Tools Designer打开UI文件崩溃问题**：1) 将`QgsMapCanvasWidget.h`中所有QGIS头文件替换为前向声明；2) 在`QgsMapCanvasWidget.cpp`开头添加完整的QGIS头文件包含；3) 确保所有QGIS类指针和引用在头文件中正确声明，避免Designer进程解析QGIS头文件时因缺少运行时环境而崩溃 | System |
| 2026-09-28 | **重构授权管理界面**：1) 新增申请码机制，用户生成加密的申请码（含机器码+CPU+计算机名）发送给开发者；2) 重写LicenseDialog UI，实现顶部标题区、状态卡片、本机信息区、Tab切换（申请授权/激活授权码）；3) LicenseManager新增接口：generateRequestCode()、getCPUInfo()、getComputerName()、getStoredStartDate()；4) 界面样式与设计图一致（深绿色主题、圆角卡片、Consolas字体） | System |
| 2026-09-28 | **修复LicenseKeyGenerator与IMAGEPS互不识别问题**：1) 根本原因：两个工程的encryptData/decryptData内部对Base64处理方向相反（IMAGEPS在外部处理Base64，LicenseKeyGenerator在内部处理）；2) swapBytes偏移量不一致（IMAGEPS从i=1开始，LicenseKeyGenerator从i=0开始）；3) HMAC签名输入格式不一致（IMAGEPS不带冒号machinePrefix+dateStr，LicenseKeyGenerator带冒号machinePrefix+":"+dateStr）；4) 修复方案：统一让LicenseKeyGenerator对齐IMAGEPS——encryptData/decryptData内部不再处理Base64，swapBytes从i=1开始，HMAC输入不带冒号 | System |

---

## 矢量数据查看功能实现

### 功能概述

参考项目"E:\Project\0508test\0508test"实现矢量数据查看功能，包括：

1. **矢量数据与影像数据精确套合显示**：自动进行坐标系统检测和转换
2. **矢量图层加载**：支持Shapefile格式（.shp）
3. **矢量图层渲染**：根据几何类型（点、线、面）自动配置渲染样式
4. **坐标系统处理**：自动检测CRS不匹配并进行坐标转换
5. **图层控制**：支持显示/隐藏切换、透明度调整、图层顺序控制
6. **错误处理**：优雅处理加载失败和格式错误
7. **统一用户体验**：矢量查看与影像查看使用相同的界面交互逻辑
8. **图层切换**：支持在不同类型图层之间无缝切换

### 修改的文件

| 文件 | 修改内容 |
|------|----------|
| `QgsMapCanvasWidget.h` | 添加矢量图层相关的成员变量、公共接口、信号和辅助函数声明 |
| `QgsMapCanvasWidget.cpp` | 实现矢量图层加载、渲染、坐标转换、显示控制、图层切换等功能 |
| `IMAGEPS.h` | 添加矢量数据文件路径列表成员变量和`on_actionOpenVectorShow`函数声明 |
| `IMAGEPS.cpp` | 实现`on_actionOpenVectorShow`函数，修改查看矢量菜单调用此函数 |

### 核心API

**QgsMapCanvasWidget 矢量图层接口**：

| 函数 | 功能 |
|------|------|
| `addVectorLayer(filePath)` | 加载矢量图层并添加到画布 |
| `removeVectorLayer(layer)` | 移除指定矢量图层 |
| `clearVectorLayers()` | 清除所有矢量图层 |
| `setVectorLayerVisibility(layer, visible)` | 设置图层可见性 |
| `setVectorLayerOpacity(layer, opacity)` | 设置图层透明度 |
| `setLayerOrder(rasterOnTop)` | 设置图层顺序 |
| `checkSpatialReferenceMatch(layer)` | 检查坐标系统匹配 |

**QgsMapCanvasWidget 图层切换接口**：

| 函数 | 功能 |
|------|------|
| `hasRasterLayer()` | 检查是否有影像图层 |
| `getRasterLayerName()` | 获取影像图层名称 |
| `getVectorLayerNames()` | 获取所有矢量图层名称列表 |
| `switchToLayer(layerName)` | 切换到指定图层 |
| `toggleLayerVisibility(layerName)` | 切换图层可见性 |
| `getAllLayerStatus()` | 获取所有图层状态（名称+可见性） |

### 统一用户体验设计

**查看影像与查看矢量的一致性**：

| 行为 | 查看影像 | 查看矢量 |
|------|----------|----------|
| 标签页切换 | 切换到索引1的标签页 | 切换到索引1的标签页 |
| 标签页标题 | 显示文件名 | 显示文件名 |
| 显示模式设置 | 设置为影像显示模式 | 设置为影像显示模式 |
| 关闭逻辑 | 统一的标签页关闭处理 | 统一的标签页关闭处理 |

### 测试用例

| 测试场景 | 预期结果 |
|----------|----------|
| 加载单个Shapefile | 矢量图层成功加载并叠加显示在影像上 |
| 加载多个Shapefile | 多个矢量图层正确叠加显示 |
| CRS匹配的矢量与影像 | 矢量与影像精确套合 |
| CRS不匹配的矢量与影像 | 自动进行坐标转换后正确套合 |
| 点要素图层 | 红色圆点标记（半径3px） |
| 线要素图层 | 蓝色线条（宽度2px） |
| 面要素图层 | 绿色半透明填充（50%透明度） |
| 设置图层透明度 | 图层透明度正确变化 |
| 切换图层可见性 | 图层正确显示/隐藏 |
| 加载无效文件 | 显示警告对话框，不崩溃 |
| 查看矢量 | 切换到标签页1，显示矢量数据 |
| 图层切换 | 视图保持连续，数据显示准确 |

---

## 修改记录：影像与参考DEM无交集时使用全球DEM兜底（2026-10-23）

### 问题描述

`IntersectCmd`（`SystemConfig::IntersectCmd`，L3143附近）是影像求交函数，输出 `TargetFile<序号>_DEM.txt`（第一行=交集数量，后续行=相交的参考DEM路径）。当原始影像与所有参考DEM无交集（或求交成果文件缺失）时，以下模块写出的任务单缺失DEM，导致后续算子异常或流程中断：

| 模块 | 原表现 |
|------|--------|
| 正射纠正 `orthorectification` | 打开成果文件失败直接 `FunctionAbnormalExit` 中断；解析为空则任务单无 `DemImageFileName` 节点 |
| 配准纠正 `AlignmentAdjustment` | 同上，直接中断整个流程 |
| 模型配准 `exemodelMatchByInter` | 任务单写 `numOfRefDems:0` |
| 控制点匹配（走 `colIntersectCmd`，读取点 `colparallelProcessSatelliteImages`） | 任务单写 `DEM:`（空值） |

### 修改方案

统一策略：**无交集（含成果文件打不开）→ 使用全球DEM兜底，只记 `PROJECT_LOG_WARNING`，不再中断流程**。

全球DEM路径：`应用程序目录/Software/etc/globaldem/globaldem.tif`（Linux为 `linux64/etc/globaldem/globaldem.tif`），与既有 `getGlobalDEM` 相关写法一致。

### 修改的文件与位置

| 文件 | 修改内容 |
|------|----------|
| `SystemConfig.h` | L126 新增 `QString getGlobalDemFilePath() const;` 声明 |
| `SystemConfig.cpp` | L14038 新增 `getGlobalDemFilePath()` 实现，返回全球DEM绝对路径 |
| `SystemConfig.cpp` | 正射纠正 L6868-6888：打开成果文件失败由 ERROR+中断 改为 WARNING 继续；解析后 `DEMpaths` 为空则追加全球DEM |
| `SystemConfig.cpp` | 配准纠正 L7263-7283：同上处理 |
| `SystemConfig.cpp` | 模型配准 L4606-4633：打开失败日志降级为 WARNING；`DEMpaths` 为空则追加全球DEM（置于 `DOMpaths.empty()` 早退之前，保证任务单不再出现 `numOfRefDems:0`） |
| `SystemConfig.cpp` | 控制点匹配 `colparallelProcessSatelliteImages` L3484-3494：先 `QFile::exists` 预检避免误报 ERROR，`demPaths` 为空则追加全球DEM并记 WARNING；消费端 `executeMainMatching` L3780-3791 原有 `size()==1 → DEM:<path>` 分支天然兼容，无需改动 |

### 不涉及的模块（已排查确认）

- 智能镶嵌 `SmartMosaic`（L9244）、影像裁切 `ImageCropping`（L10246）、匀色 `ImageColorCorrection`（L12498）：读取的是**影像-影像**求交成果（`TargetFile*_Image.txt` / 镶嵌列表），任务单无DEM节点，不适用本兜底
- 绝对定位精度质检 `ImageAbsPositPrecCheck`：按需求不改动

### 验证用例

| 用例 | 输入 | 预期结果 |
|------|------|----------|
| 1 | `TargetFile0_DEM.txt` 首行为2，含2行DEM路径 | 任务单写2个 `DemImageFileName`，行为与原来一致 |
| 2 | `TargetFile0_DEM.txt` 首行为0（无交集） | 任务单写1个 `DemImageFileName` = 全球DEM，日志记 WARNING |
| 3 | 求交成果文件缺失/打不开 | 不再中断流程；任务单写全球DEM，日志记 WARNING |
| 4 | 模型配准：DEM无交集但DOM有交集 | 任务单 `numOfRefDems:1` + 全球DEM路径 |
| 5 | 控制点匹配：`<baseName>_DEM.txt` 缺失或为0 | 任务单 `DEM:<全球DEM路径>`，匹配流程继续 |

---

## 修改记录：算子 .log 文件 [ERROR] 自动扫描与三重输出（2026-10-23）

### 问题描述

各模块（正射纠正、配准纠正、影像镶嵌、匀色、平差等）调用外部算子（如 `PSOrthoCmd.exe`、`PSMosaic.exe`）完成后，算子在其输出目录写 `<任务单基名>.log`。之前流程结束时**不会**自动读取该 log，算子内部的 `[ERROR]` 只会写进文件静默丢失。用户遇到"任务执行完毕但产物不对"时要手动找 log，排查困难。

### 方案

统一在所有 `QProcess::finished` 回调入口插入"log 错误扫描 → 报告"钩子。算子成功时 log 可能不存在（只写 stdout），扫描返回空列表 → 静默跳过；算子写了 `[ERROR]` 则三重输出：

| 渠道 | 形式 |
|------|------|
| 界面 log 日志 | `logEdit->append` |
| 项目日志 | `PROJECT_LOG_ERROR`（持久化） |
| 弹窗 | `QMessageBox::warning`（非阻塞，不打断队列后续任务） |

### 核心工具函数（3 个）

| 函数 | 作用 |
|------|------|
| `collectLogErrors(logFilePath)` | 读 log 文件，匹配行首 `[ERROR]`，返回错误行列表；文件不存在或打不开返回空列表 |
| `reportLogErrorsIfAny(logFilePath, moduleTitle, taskDesc, operatorDisplayName)` | 调 collectLogErrors → 非空则三重输出；弹窗内容格式 `"[模块 3/10] 算子报错:\n错误行...\n(来自: log文件名, 完整错误共 N 行)"`，最多展示前 10 条，多余的提示"其余 N 行省略" |
| `operatorDisplayNameFromPath(operatorPath)` | 静态工具，从 `Software/DsmMatch_64/PSOrthoCmd.exe` 提取 `PSOrthoCmd` |

### 修改位置清单（14 处 `QProcess::finished` 全覆盖）

**批量入口（startNextTasks 统一覆盖多模块）：**

| 位置 | 覆盖的模块 |
|------|------------|
| `startNextTasks` finished 回调 | 正射纠正 / 配准纠正 / 影像匀色 / 影像融合 / 金字塔创建 / 影像云检 / 缩略图 / 模型配准 / 连接点匹配 / 控制点匹配 / 真彩色转换 / 智能镶嵌 / 影像裁切 —— 以及 `IntersectCmd`、`colIntersectCmd` 求交算子（它们内部也走 `startNextTasks`） |
| `startNextTaskcols` finished 回调 | 控制点匹配失败二次执行 |
| `startNextTasksIRange` finished 回调 | 影像范围计算 |

**零散一次性 QProcess：**

| 位置 | 算子 | 模块 |
|------|------|------|
| L3046 | PSSatATMatchTaskMakerCmd | 连接点匹配任务单生成 |
| L5453 | PSSatModelMakerCmd | 自由网平差模型配对 |
| L5864 | PSBundleCmd | 自由网平差解算 |
| L6091 | PSSatModelMakerCmd | 控制网平差模型配对 |
| L6494 | PSBundleCmd | 控制网平差解算 |
| L7684 | PSSatModelMakerCmd | 影像融合模型配对（lambda capture list 从 `[this, process]` 扩为 `[this, process, xmlPath, authCmd]`） |
| L8527 | PSCalDodgingCoefCmd | 匀色系数计算 |
| L8760 | PSMosaic | 影像镶嵌 |
| L9054 | PSDemMosaicCmd | 快速镶嵌 |
| L9178 | PSMosaicX | 智能镶嵌镶嵌线生成 |
| L9582 | PSMapSpitCmd | 裁切矢量（2026-10-29 补齐遗漏钩子） |

> 每个钩子用 `QFileInfo(taskFilePath).completeBaseName() + ".log"` 推导 log 路径（算子通常与任务单同目录输出同名 log）。taskFilePath 来源：批量入口用 `TaskInfo.taskFilePath`，零散 QProcess 用 lambda 外层的 `xmlPath`/`outputPath`/`filePath`/`freeXmlPath` 变量（都是 lambda `[=]` 捕获列表能访问到的）。

### 修改的文件

| 文件 | 改动 |
|------|------|
| `SystemConfig.h` | L129-133 新增 3 个私有函数声明 |
| `SystemConfig.cpp` | L7 新增 `#include <QMessageBox>`；L8 新增 `#include <QTimer>`；函数实现 3 个辅助函数；14 处 `QProcess::finished` 回调入口各加一段钩子代码（与回调一一对应，已核对） |

### 边界处理

| 情况 | 预期 |
|------|------|
| 算子正常成功 | log 不存在或只有 `[INFO]` → collectLogErrors 返回空 → 静默跳过，界面不变 |
| 算子写了 `[ERROR]` 但 exitCode==0（非致命） | 三重输出告警，流程继续不中断 |
| log 被锁定/权限不足 | collectLogErrors 打 `PROJECT_LOG_WARNING` 返回空 |
| 批量跑完多个 task，第 3 个出错 | 弹窗显示 `"[正射纠正 任务3/10] PSOrthoCmd 报错:..."`，其他 9 个正常不弹窗 |
| 弹窗内容超过 10 行 | 显示前 10 行 + "... 其余 N 行省略"，避免弹窗过长 |

### 验证用例

| 场景 | 输入 | 预期 |
|------|------|------|
| 正射纠正算子成功 | log 仅 `[INFO]` | 无弹窗、无 ERROR 日志 |
| 正射纠正算子报错 | log 含 `[ERROR]Can not create xxx.tif` | 弹窗 + logEdit + PROJECT_LOG_ERROR |
| 算子崩溃 | 无 log 或 log 截断 | 已有 `.moni` 文件检查兜住"任务未完成"提示，新增钩子自然跳过 |
| 控制网平差解算 | `PSBundleCmd.log` 含 ERROR | 弹窗 `[控制网平差 解算]` + PROJECT_LOG_ERROR |

### Bug 修复记录：点击弹窗 OK 后崩溃（2026-10-26）

**现象**：正射纠正弹窗（如"[****正射纠正 任务2/4] PSOrthoCmd 报错"）点击 OK 后，程序崩溃在 `startNextTasks` 收尾处的 `emit orthorectificationFinished()`。

**根因**：`QMessageBox::warning` 模态弹窗在 `finished` 回调**中间**打开局部事件循环等待点击，期间主线程继续分发事件——后续 task（如任务 3/4）的 finished 信号被**嵌套执行**（重入）。当最后一批 task 在弹窗事件循环里完成收尾（`ModelMutex.unlock()` + `emit xxxFinished()`），用户点击 OK 后原回调从弹窗处恢复继续执行，走到同一收尾代码：互斥锁**二次 unlock**（未定义行为）+ 收尾信号**二次 emit**（主窗口槽访问已重置状态）→ 崩溃。

**修复（方案A，最小改动）**：`reportLogErrorsIfAny` 中日志/logEdit 输出保持同步，弹窗用 `QTimer::singleShot(0, this, ...)` 延迟到当前 finished 回调栈完全退出后再弹出。回调从头到尾同步执行完（收尾只执行一次），弹窗在安全点依次弹出；多个错误弹窗排队依次出现属预期行为。该函数为 14 处钩子共用，改一处即全覆盖。附带新增 `#include <QTimer>`。

**弹窗格式（2026-10-29 已修正）**：`"[模块名 任务3/10] 算子名 报错: [ERROR]行... (来自: log文件名, 完整错误共 N 行)"`。模块名会去掉界面用的 `****` 前缀（`cleanTitle.remove('*')`），并包含算子可执行文件名（从 `TaskInfo.operatorName`/`authCmd` 用 `QFileInfo::completeBaseName()` 提取）。

**验证用例**：

| 场景 | 预期 |
|------|------|
| 4 个正射任务，任务2报错，弹窗期间任务3/4完成 | 不再崩溃；收尾信号只 emit 一次；点击 OK 后弹窗正常关闭 |
| 多个 task 连续报错 | 各回调同步执行完毕后，弹窗按完成顺序依次弹出 |
| 弹窗未点击时 SystemConfig 被销毁 | `singleShot` 带 context object（this），对象销毁后 lambda 不执行，安全 |

---

## 参考影像「影像求交」功能（2026-11-17）

### 目标

- 参考数据列表右键新增「影像求交」，支持多选参考影像批量处理。
- 不再调用 `PSIntersectCmd` / `colIntersectCmd` 算子，改用 GDAL（掩膜/多边形化）+ QGIS `QgsGeometry`（几何运算）的新引擎。
- 支持参考影像、原始影像分别选择「外接矩形 / 实际有效像素范围」。
- 支持按“交集面积占较小影像面积百分比”配置相交阈值，默认 0%。
- 求交成果保存到 `工程目录/Temp/ImageInfo/Intersect`，重新打开工程可直接复用。
- 控制点匹配、正射纠正、配准纠正、模型配准改为“先查成果、缺失再计算”。

### 目录与文件

| 路径 | 说明 |
|------|------|
| `Temp/ImageInfo/Intersect/config.json` | 求交配置 |
| `Temp/ImageInfo/Intersect/Geometry/*.json` | 单幅影像几何缓存 |
| `Temp/ImageInfo/Intersect/<原图>_DOM.txt` | 相交参考 DOM 列表（首行数量） |
| `Temp/ImageInfo/Intersect/<原图>_DEM.txt` | 相交参考 DEM 列表（首行数量） |
| `Temp/ImageInfo/Intersect/<原图>_Intersect.json` | 详细求交结果与指纹 |

所有 txt 使用 UTF-8 编码；读取端兼容带/不带 BOM 的 UTF-8，并兼容旧本地编码文件。

### 核心实现

| 文件 | 作用 |
|------|------|
| `IMAGEPS/ImageIntersectEngine.h/.cpp` | 新增求交引擎：GDAL 掩膜/多边形化 + QGIS `QgsGeometry` 几何运算、并行求交、缓存读写、兼容 txt 输出 |
| `IMAGEPS/IMAGEPS.cpp` | 新增「影像求交」菜单处理、配置对话框、进度与汇总；迁移融合配准以外的菜单入口 |
| `IMAGEPS/SystemConfig.cpp` | 新增 `prepareIntersectionResults()`；迁移控制点匹配、正射纠正、配准纠正、模型配准 |
| `bin/config/mainWindowConfig/contextMenu/参考数据列表.csv` | 新增 `影像求交,TRUE` |

### 算法要点

**几何库分工（关键约束）**

项目使用的静态 `gdal.lib`（约 170MB）**未启用 GEOS**，`OGRGeometry::Intersection/MakeValid/Simplify` 运行时会报 `ERROR 6: GEOS support not enabled.`。因此引擎分工如下：

| 环节 | 使用的库 |
|------|---------|
| 打开影像、读取 GeoTransform / 投影 / MaskBand | GDAL |
| 有效像素掩膜降采样、`GDALPolygonize` 多边形化 | GDAL |
| 外接矩形、交集、面积、`simplify`、`makeValid` | QGIS `QgsGeometry`（自带 GEOS） |
| 不同坐标系参考影像的坐标转换 | OGR `OGRCreateCoordinateTransformation` |

> 注意：`ImageIntersectEngine.cpp` 顶部必须定义 `_USE_MATH_DEFINES`，否则 QGIS 头文件报 `M_PI` 未定义。

1. 外接矩形：由 GeoTransform 计算四角点，支持旋转影像。
2. 有效像素范围：读取 GDAL MaskBand（兼容 NoData/Alpha），降采样到最多 2048×2048，`GDALPolygonize` 后用 QGIS `makeValid + simplify` 修复与简化。
3. 多波段：各波段掩膜按 AND 合成，所有波段均有效才算有效像素；无 NoData/Alpha 时退化为外接矩形。
4. 不同坐标系：参考影像几何用 OGR 转换到原始影像坐标系（`OAMS_TRADITIONAL_GIS_ORDER`），再用 `QgsGeometry` 求交。
5. 相交判定：

```text
overlapRatio = 交集面积 / min(原始影像面积, 参考影像面积) × 100%
相交 = 交集面积 > 0 且 overlapRatio >= 阈值
```

6. 性能：外接矩形预筛、几何内存+磁盘缓存、掩膜降采样、`QtConcurrent` 并行、结果指纹复用。

### 缓存与复用

- 几何缓存按“影像路径 + 范围模式 + 采样尺寸 + 文件大小/修改时间”校验。
- 结果缓存按“config 指纹 + 原始影像指纹 + 参考影像指纹”校验。
- 配置或影像变化时只重算受影响部分；其他类型成果保留。
- 模块调用 `prepareIntersectionResults()` 后，同时写模块原有目录的 `TargetFile<i>_DOM/DEM.txt` 或 `<base>_DOM/DEM.txt`，下游任务单生成代码无需改动。

### 验证用例

| 场景 | 预期 |
|------|------|
| 1 幅参考 DOM + 1 幅重叠原始影像 | `_DOM.txt` 首行 1，包含参考路径 |
| 1 幅参考 DOM + 1 幅不重叠原始影像 | `_DOM.txt` 首行 0 |
| 3 幅参考 DOM/DEM + 2 幅原始影像批量 | 每幅原始影像分别生成 `_DOM.txt` / `_DEM.txt` |
| 参考有效范围 + 原始外接矩形 | 黑边/NoData 不参与有效范围，原始影像按矩形参与 |
| 阈值 10%，仅 2% 边缘重叠 | 判定不相交 |
| 4 波段带 Alpha 影像 | 掩膜正确识别有效像素 |
| 不同投影影像 | 坐标转换后正确求交 |
| 关闭工程再打开重复求交 | 缓存命中，不重复计算，结果一致 |
| 损坏/无地理参考影像 | 记录警告，其他影像继续处理 |
| 正射纠正/配准纠正/模型配准/控制点匹配 | 任务单 DOM/DEM 节点与旧流程一致，且不再启动 `PSIntersectCmd.exe` |

### Bug 修复：RPC 影像提示“缺少地理变换信息”（2026-11-18）

**现象**：部分吉林一号 PAN/MSS 影像右键执行「影像求交」时提示“影像缺少地理变换信息”，无法参与计算。

**根因**：这些 L1 影像没有仿射 GeoTransform，但包含完整 RPC 元数据和同名 `_rpc.txt`。引擎原先只调用 `GetGeoTransform()`，未处理 RPC-only 影像。

**修复**（仅修改 `IMAGEPS/ImageIntersectEngine.cpp`）：

1. GeoTransform 缺失时读取 GDAL `RPC` 元数据域，使用 `GDALCreateRPCTransformer` 将像素/行号转为 WGS84 经纬度，高程采用 `HEIGHT_OFF`。
2. 外接范围沿四边按约 256 像素间隔采样（每边最多 128 段），避免只转四角忽略 RPC 非线性。
3. 有效像素掩膜先在像素坐标中 `GDALPolygonize`，再递归转换多边形、内环及 MultiPolygon 的所有顶点，最后沿用 QGIS 简化和有效性修复。
4. RPC 转换器使用 RAII 释放；只有 GeoTransform 和 RPC 都缺失时才报告地理参考警告。
5. 引擎及缓存版本由 `1.0` 升至 `1.1`，旧失败缓存自动失效并重算一次；已有 txt/json 成果格式不变。

**验证结果**：

| 用例 | 结果 |
|------|------|
| 用户的 PAN 影像自求交 | 无警告，`intersects=true`，重叠率 100% |
| 用户的 MSS 影像自求交 | 无警告，`intersects=true`，重叠率 100% |
| 用户的 PAN 与 MSS 求交 | 无警告，正确判定外接矩形不相交 |
| 带 NoData 的 RPC 测试影像 | 有效范围成功多边形化并转经纬度，`allValid=false`，正常相交 |
| 原有仿射影像回归 | 重叠率仍为 `60.78933880061507%`，与修改前一致 |
| Release x64 主工程 | 编译、链接成功 |

### Bug 修复：RPC 影像提示“缺少坐标系信息”（2026-11-18）

**现象**：更多吉林一号 RPC 影像（`0011 MSS`、`0012 PAN`、`0012 MSS`）执行「影像求交」时提示“影像缺少坐标系信息”。

**根因**：这些影像同样没有 GeoTransform，已进入 RPC 分支。RPC 分支通过 `importFromEPSG(4326)` 构造 WGS84 坐标系，但程序运行环境的 PROJ 默认搜索路径中找不到 `proj.db`（工程的数据库位于 `3thirdPar/PROJ/share/proj/proj.db`），导致坐标系构造返回空。

**修复**：

1. 引擎初始化时调用 `ensureProjSearchPaths()`：优先沿用 `PROJ_DATA` / `PROJ_LIB` 环境变量；无效时从程序目录和当前目录向上最多 5 层，查找 `3thirdPar/PROJ/share/proj`、`share/proj`、`proj` 下的 `proj.db`，找到后同时设置环境变量和 `OSRSetPROJSearchPaths()`。
2. `wgs84SrsWkt()` 增加不依赖数据库的 WGS84 WKT1 兜底定义，即使 `proj.db` 完全不可用，RPC-WGS84 影像之间也能正常求交。
3. 引擎及缓存版本由 `1.1` 升至 `1.2`，旧的“缺少坐标系信息”失败缓存自动失效重算。
4. 不修改任何环境变量配置文件，也不影响已有仿射影像和 QGIS 自身配置。

**验证结果**（清除 `PROJ_LIB` / `PROJ_DATA` 环境变量，模拟实际运行环境）：

| 用例 | 结果 |
|------|------|
| `0012 MSS` 自求交 | 无警告，`intersects=true`，重叠率 100% |
| `0012 PAN` 自求交 | 无警告，`intersects=true`，重叠率 100% |
| `0011 MSS` 自求交 | 无警告，`intersects=true`，重叠率 100% |
| PROJ 数据目录 | 自动解析为 `D:\IMAGEPS_DESKTOP\IMAGEPS\3thirdPar\PROJ\share\proj` |
| `EPSG:4326` 构造 | 成功，不再输出 `Cannot find proj.db` |
| Release x64 主工程 | 编译、链接成功 |

### 优化：业务模块复用右键求交成果（2026-11-18）

**现象**：右键执行过「影像求交」后，控制点匹配、正射纠正等模块日志仍显示“读取已有求交成果 0%”，随后像是重新求交。

**排查结论**：

1. 用 `F:\T1103\test_Project` 实测，右键生成的几何缓存与结果缓存均存在，控制点匹配在 1 秒内完成，**缓存实际命中**。
2. 问题出在日志：进度回调只打印 0/40/100 三个节点，即使全部复用也会打印“两两求交计算”，看起来像重算。
3. 另一个真实缺陷：结果缓存指纹包含“相交阈值”，仅调整阈值也会让整批结果失效，触发无谓重算。
4. 右键对话框的“记住本次配置”取消勾选时，业务模块会读取到旧配置，导致范围模式不一致而重算。

**修复**：

1. 结果缓存指纹移除阈值，只保留“参考范围模式 | 原始范围模式 | 采样尺寸”；阈值在读取缓存后按当前值重新判定，不触发几何或配对重算。
2. 引擎新增复用/新计算计数，进度文案在全部命中时显示“复用已有求交成果”，部分命中时显示“复用 X 组，新计算 Y 组”，不再出现误导性的“两两求交计算”。
3. 业务模块与右键汇总都会输出“复用已有 X 组，新计算 Y 组”，右键汇总同时显示该统计。
4. 右键配置对话框保存配置改为**始终写入** `config.json`，避免模块读到旧配置。
5. 模块进度回调改为按阶段输出，不再按百分比取模丢弃信息。

**验证结果**（工程 `F:\T1103\test_Project`，6 幅原始影像 × 3 幅参考影像）：

| 轮次 | 复用 | 新计算 | 相交组数 | 耗时 |
|------|------|--------|---------|------|
| 第 1 轮（阈值 0） | 12 | 0 | 14 | 118 ms |
| 第 2 轮（阈值 0） | 12 | 0 | 14 | 118 ms |
| 第 3 轮（阈值 99.5） | 12 | 0 | 10 | 117 ms |
| 第 4 轮（阈值 0） | 12 | 0 | 14 | 115 ms |

结论：模块复用已有成果；仅调整阈值时相交判定即时生效，且不产生重算。

**日志可读性补充（2026-11-19）**：模块求交日志增加参考数据类型标识，并区分 DOM / DEM 两批调用；`保存求交成果 85%` 改为更准确的 `写出求交清单 90%`。例如：

```
控制点匹配[DOM] 读取已有求交成果 0%
控制点匹配[DOM] 复用已有求交成果 20%
控制点匹配[DOM] 写出求交清单 90%
控制点匹配[DOM] 求交完成 100%
控制点匹配[DOM] 求交成果：复用已有 6 组，新计算 0 组
控制点匹配[DEM] …… 复用已有 12 组，新计算 0 组
```

DOM 组数 = 原始影像数 × DOM 参考数，DEM 组数 = 原始影像数 × DEM 参考数，因此两批数字不同属正常现象。

### 优化：影像求交配置纳入系统配置页并与右键菜单双向同步（2026-11-19）

**目标**：把影像求交参数同时暴露到系统配置页「运行环境」下的「影像求交」分组，并与右键「影像求交」对话框共用同一份配置，任意一处修改另一处立即生效。

**控件与默认值**（`SystemConfig.ui`，`groupBox_25`）：

| 控件名 | 含义 | 选项/范围 | 默认值 |
|--------|------|-----------|--------|
| `intersect_referenceRangeBox` | 参考影像范围 | 外接矩形 / 实际有效像素范围 | 实际有效像素范围 |
| `intersect_originalRangeBox` | 原始影像范围 | 外接矩形 / 实际有效像素范围 | 外接矩形 |
| `intersect_thresholdBox` | 相交判断阈值 | 0~100，2 位小数，后缀 `%` | 0 |
| `intersect_maskSampleBox` | 有效范围采样尺寸 | 256~8192，步长 256 | 2048 |

原先的通用命名 `comboBox_5`、`comboBox_6`、`doubleSpinBox`、`spinBox` 及对应 `label_119/121/123/125` 已改为上表的语义化命名，下拉框补全了选项，默认组合与右键入口保持一致。

**保存与加载**（`SystemConfig.cpp`）：

- `saveSettings()` 新增 `[ImageIntersect]` 分组，写入 `referenceRange`、`originalRange`、`thresholdRatio`、`maskSampleSize`。
- `loadSettings()` 读取同一分组，缺省时回落到上述默认值，并通过 `setImageIntersectConfig()` 写回控件。
- 新增 `imageIntersectConfig()` / `setImageIntersectConfig()` / `loadImageIntersectConfigFromProject()` / `saveImageIntersectConfigToProject()` 四个方法，作为系统配置页与求交引擎之间的桥接层。

**双向实时同步**：

```mermaid
flowchart TD
    A[系统配置页 4 个控件] -->|值变化| B[saveImageIntersectConfigToProject]
    B --> C[工程 Temp/ImageInfo/Intersect/config.json]
    C -->|打开页面时| D[loadImageIntersectConfigFromProject]
    D --> A
    C --> E[右键影像求交对话框初值]
    E -->|确定| F[config.save]
    F --> G[setImageIntersectConfig 回写控件]
    G --> A
    A --> H[各业务模块 prepareIntersectionResults]
    C --> H
```

- 页面控件变化即写入当前工程 `config.json`（工程未打开时只改内存值，不落盘）。
- `setImageIntersectConfig()` 内部使用 `QSignalBlocker`，回写控件时不会再次触发保存，避免循环。
- 右键入口打开对话框前先 `loadImageIntersectConfigFromProject()` 同步工程配置，确定后把对话框结果回写页面控件，因此两处无需手动刷新。
- 取消/关闭系统配置窗口后，影像求交参数以工程 `config.json` 为准重新加载，避免被 ini 旧值覆盖。
- 「忽略已有缓存，强制重新计算」属于一次性执行选项，仍只保留在右键对话框中，不进入系统配置页持久化，避免长期开启导致每次重算。

**验证**：Release x64 编译、链接成功；`ui_SystemConfig.h` 已正确生成 4 个新控件及下拉选项、默认索引。

### 优化：求交界面卡顿与复用成果仍慢（2026-11-20）

**现象**：

1. 右键执行「影像求交」时界面卡住，无法操作。
2. 已经求交过的工程，在控制点匹配、正射纠正等模块中复用成果依旧很慢，并伴随界面卡住。

**根因**：

1. 求交的几何与两两配对计算通过 `QtConcurrent::blockingMap` 在 UI 线程内同步等待，右键入口和模块入口都直接阻塞主线程，因此界面冻结。
2. 缓存虽然命中，但每次调用仍有大量无谓开销：
   - `normalizePath()` 每次都调用 `QFileInfo::canonicalFilePath()`，会逐段解析磁盘路径；
   - 结果缓存校验对“原始影像 × 参考影像”逐对执行 `QFileInfo::exists/size/lastModified`；
   - 无论是否命中，都对每幅原始影像重写 `_Intersect.json`、`_DOM.txt`、`_DEM.txt`。
   三者叠加形成 O(原始×参考) 次磁盘 stat 与 O(原始) 次全量写盘，数据量大时体感与重新求交接近。

**修复**：

| 位置 | 修改 |
|------|------|
| `ImageIntersectEngine` | 路径归一化结果、文件大小/修改时间加入线程安全缓存，消除重复 stat |
| `runInternal` | 本次全部命中缓存时跳过结果 JSON 重写；清单 txt 仅在缺失时补写 |
| `IMAGEPS::runReferenceImageIntersect` | 求交改到后台线程，主线程循环刷新进度对话框，可取消，界面保持响应 |
| `SystemConfig::prepareIntersectionResults` | 模块内求交同样后台执行，主线程按阶段刷新日志，界面不再冻结 |

```mermaid
flowchart LR
    A[主线程 UI] -->|启动| B[后台线程 求交引擎]
    B -->|进度 原子变量| C[进度对话框]
    A -->|每 10ms| C
    C -->|取消| B
    B -->|完成| D[主线程 汇总/写兼容清单]
```

**验证结果**（`F:\T1103\test_Project`，6 幅原始 × 3 幅参考，共 12 组）：

| 场景 | 修改前 | 修改后 |
|------|--------|--------|
| 全命中 1 轮 | 约 118 ms | 13 ms |
| 连续 3 轮全命中 | 每轮重写 json/txt | 13/13/13 ms，json/txt 均未重写 |
| 强制重算 | — | 269 ms，结果与清单正确 |
| 单对影像 强制重算 → 再复用 | — | 44 ms → 2 ms |
| 界面响应 | 完全冻结 | 进度框可刷新、可取消 |

### 优化：模块求交等待保持响应并给出进度反馈（2026-11-20，v2.8）

**现象**：上百幅影像的工程，在控制点匹配、模型配准、正射纠正、配准纠正中复用或重算求交成果时，界面持续 5 秒以上没有任何反馈，点击无响应，看起来像卡死。

**根因**：

1. `prepareIntersectionResults` 的等待循环使用 `QEventLoop::ExcludeUserInputEvents`，求交期间所有鼠标/键盘事件被丢弃，窗口虽然重绘但不能操作。
2. 模块侧求交没有进度界面，只在运行日志里按 20% 打一行；上百幅重算属于真实计算量，用户无法区分“正在计算”和“程序卡死”。
3. 重算时每幅影像要计算有效像素掩膜（`maskSampleSize=2048`），这部分是必要计算，无法靠缓存消除。

**修复**（只改 `SystemConfig::prepareIntersectionResults`，不影响右键入口与引擎逻辑）：

| 位置 | 修改 |
|------|------|
| 等待循环 | `ExcludeUserInputEvents` 改为 `AllEvents`（20ms 超时），窗口保持重绘与事件处理 |
| 进度反馈 | 求交超过 200ms 时自动弹出应用级模态 `QProgressDialog`，显示“模块名[DOM/DEM] 阶段 + 百分比”；200ms 内完成的复用不弹框，避免闪烁 |
| 防重入 | 模态框阻断主界面操作，叠加各模块原有的 `ModelMutex`，计算期间无法再次触发模块 |
| 取消按钮 | 不提供（模块未处理取消返回值，中途取消会拿到不完整清单） |
| 耗时日志 | 新增“求交耗时：配置 xms, 求交 xms, 写清单 xms, 总计 xms”，同时写入运行日志与工程日志，便于定位瓶颈 |

```mermaid
flowchart TD
    A[模块入口 持有 ModelMutex] --> B[prepareIntersectionResults]
    B --> C[后台线程 读缓存 + 几何计算 + 两两求交]
    B --> D[后台线程 写兼容清单 txt]
    B --> E{主线程等待循环 AllEvents}
    E -->|超过 200ms| F[弹出应用级模态进度框]
    F -->|阶段文字 + 百分比| E
    E -->|完成| G[输出复用/新计算统计]
    G --> H[输出分阶段耗时日志]
```

**预期日志**（模块运行时）：

```
控制点匹配[DEM] 复用 120 组，新计算 0 组 20%
控制点匹配[DEM] 写出求交清单 90%
控制点匹配[DEM] 求交完成 100%
控制点匹配[DEM] 求交成果：复用已有 120 组，新计算 0 组
控制点匹配[DEM] 求交耗时：配置 1ms, 求交 620ms, 写清单 180ms, 总计 830ms
```

**验证**：Release x64 编译通过；本机 MSBuild 命令行链接阶段受 `rc.exe` 权限限制（`LNK1158`），改用 `/p:GenerateManifest=false` 完成链接验证，在 Visual Studio 内正常生成不受影响。

### 优化：求交清单写盘与缓存读取并行（2026-11-20，v2.9）

**实测基线**（用户现场日志，控制点匹配）：

```
控制点匹配[DOM] 复用已有 192 组，新计算 0 组
控制点匹配[DOM] 求交耗时：配置 0ms, 求交 1247ms, 写清单 3467ms, 总计 4724ms
控制点匹配[DEM] 复用已有 24 组，新计算 0 组
控制点匹配[DEM] 求交耗时：配置 0ms, 求交 1056ms, 写清单 25ms, 总计 1086ms
```

**结论**：瓶颈不在几何计算（本次全部复用），而在两处**逐幅串行的磁盘操作**：

1. `writeLegacyLists` 逐幅写兼容清单，每写一个文件都要 `QSaveFile` 新建临时文件再改名；DOM 一批耗时 3467 ms，占该次总耗时的 73%。
2. 读取已有结果缓存时，逐幅 `loadResultCache` 内部对每对“原始 × 参考”做磁盘 stat，全部串行；DOM 1.25s、DEM 1.06s，两批还要各做一遍。

**修复**（仅改 `ImageIntersectEngine`）：

| 位置 | 修改 |
|------|------|
| `writeLegacyLists` | 先按幅整理清单内容，再用 `idealThreadCount-1` 分片并行写盘；写前与现有文件逐字节比较，内容一致直接跳过 |
| `runInternal` 缓存读取 | 逐幅读取结果缓存改为同一专用线程池并行 |
| `runInternal` 汇总阶段 | 逐幅合并、写结果缓存、写清单同样并行，最后在主线程统一写入 `m_results` |
| 清单格式 | 仍为 UTF-8 无 BOM、CRLF 换行、首行数量，与旧文件逐字节兼容；内容一致时完全不触碰文件 |

```mermaid
flowchart LR
    A[并行读结果缓存] --> B[合并/统计]
    B --> C{有待计算?}
    C -->|否| D[并行写清单 内容相同则跳过]
    C -->|是| E[并行几何计算 + 两两求交]
    E --> D
    D --> F[主线程汇总结果]
```

**预期效果**：复用场景下 DOM 写清单由 3.4 秒降到百毫秒级，求交由 1.2 秒降到数百毫秒；首次重算的几何计算量不变。

**实测验证**（用户现场，控制点匹配，全部复用）：

| 批次 | 改前总计 | 改后总计 | 其中求交 | 其中写清单 |
|------|---------|---------|---------|-----------|
| DOM（192 组） | 4724 ms | 321 ms | 303 ms | 2 ms |
| DEM（24 组） | 1086 ms | 417 ms | 394 ms | 3 ms |

写清单从 3467 ms 降到 2 ms（内容未变直接跳过），两批总耗时由 5.8 秒降到 0.74 秒。

**配套调整**：模块进度框弹出阈值由 200 ms 提高到 500 ms，复用场景不再出现进度框一闪而过；只有真正重算（秒级以上）才弹出。

**验证**：Release x64 编译、链接通过。

### 优化：控制点匹配/模型配准 DOM+DEM 合并为一次求交（2026-11-20，v2.10）

**背景**：上轮优化后单批已降到 300~400 ms，但控制点匹配与模型配准仍是 DOM、DEM 各跑一遍：每遍都要读取全部原始影像的结果缓存、逐幅汇总、写结果 json，两遍总耗时约 740 ms。

**改动**：

| 位置 | 修改 |
|------|------|
| `SystemConfig.h` | 新增合并重载 `prepareIntersectionResults(originals, domRefs, demRefs, outputDir, indexedNaming, moduleName)` 与私有统一实现 |
| `SystemConfig.cpp` | 原单类型方法保留，改为一行转发到统一实现；正射纠正、配准纠正调用点不变 |
| 统一实现 | 两种类型都有参考影像时调用 `engine.run()`，一次 `runInternal` 同时处理两类；只有单一类型时仍走 `ensureIntersections()`，行为与改动前一致 |
| 兼容清单 | 在后台分别调用 `writeLegacyLists("DOM")` / `writeLegacyLists("DEM")`，输出文件名与内容不变 |
| 调用点 | 控制点匹配、模型配准由两次调用合并为一次；原先只声明未使用的 `domIntersectMap` / `demIntersectMap` 删除 |
| 日志 | 两行 `[DOM]`、`[DEM]` 合并为一行 `[DOM+DEM]`，进度与耗时也统一为一行 |

```mermaid
flowchart TD
    A[控制点匹配 / 模型配准] --> B[一次 prepareIntersectionResults]
    B --> C[engine.run DOM+DEM<br/>只读一遍结果缓存]
    C --> D[后台写 DOM 清单]
    D --> E[后台写 DEM 清单]
    E --> F[日志: DOM+DEM 复用/新计算 + 耗时]
```

**兼容性**：结果缓存 schema、缓存指纹、`_DOM.txt` / `_DEM.txt` / `_Intersect.json` 格式均未变化，旧工程成果继续可用；强制重算时两类同时失效，与原来依次各失效一次结果等价。

**预期**：两批合计由约 740 ms 降到 450 ms 左右；首次重算时几何计算量不变（原来两遍各算一次几何，现在只算一次）。

**验证**：Release x64 编译、链接通过；实际耗时待现场复测。

### 编译说明

新增 `ImageIntersectEngine.cpp` 引用了 `qgsgeometry.h` / `qgsrectangle.h`，使用工程已有的 `qgis_core.lib` 链接配置，无需新增库依赖；GDAL 使用工程已有的静态 `gdal.lib`。

本次开发环境编译时使用显式工具路径（避免本机 MSBuild 未识别 VC 工具链）：

```powershell
msbuild IMAGEPS.sln /t:Build /p:Configuration=Release /p:Platform=x64 `
  /p:VCInstallDir="D:\vs2022\Community\VC\" `
  /p:CLToolPath="D:\vs2022\Community\VC\Tools\MSVC\14.44.35207\bin\HostX64\x64" `
  /p:CLToolExe="cl.exe" `
  /p:LinkToolPath="D:\vs2022\Community\VC\Tools\MSVC\14.44.35207\bin\HostX64\x64" `
  /p:LinkToolExe="link.exe" `
  /p:LIBToolPath="D:\vs2022\Community\VC\Tools\MSVC\14.44.35207\bin\HostX64\x64" `
  /p:LIBToolExe="lib.exe" `
  /p:GenerateManifest=false /p:TrackFileAccess=false
```

正常在 Visual Studio 中打开解决方案直接生成即可，无需这些额外参数。

### 新增：引擎/原生算子复选框（2026-11-30，v2.11）

**需求**：在 SystemConfig「影像求交」分组里加一个复选框，勾选走自研引擎、不勾走原生 `IntersectCmd.exe`，即时生效无需重启。

**覆盖的业务场景**（5 个模块）：

| # | 模块 | 自研路径 | 原生路径 | 分支点 |
|---|---|---|---|---|
| 1 | 控制点匹配 | `prepareIntersectionResults` DOM+DEM | `colIntersectCmd` | `controlPointsMatch()` |
| 2 | 模型配准 | `prepareIntersectionResults` DOM+DEM | `IntersectCmd` DOM + DEM | `modelMatchByInter()` |
| 3 | 正射纠正 | `prepareIntersectionResults` DEM | `IntersectCmd` DEM | `orthorectification()` |
| 4 | 配准纠正 | `prepareIntersectionResults` DEM | `IntersectCmd` DEM | `AlignmentAdjustment()` |
| 5 | 精度质检 | `prepareIntersectionResults` DOM+DEM | `IntersectCmd` DEM→信号→DOM | `ImageAbsPositPrecCheck()` |

右键入口（IMAGEPS.cpp）不分支 —— 它是 Temp/ImageInfo/Intersect 成果的唯一生产者，原生算子无法产出该目录，因此始终使用自研引擎。

**改动内容**：

| 位置 | 修改 |
|---|---|
| `SystemConfig.ui` | 复选框 `intersect_useEngineCheckBox`，默认勾选，加 tooltip 说明两种模式 |
| `SystemConfig.cpp connect` | `toggled` 信号即时写入 `[ImageIntersect] useEngine` 键 |
| `saveSettings / loadSettings` | 持久化 useEngine 布尔值 |
| `ImageAbsPositPrecCheck` | 状态机重构：消费者代码从 case 0 嵌套信号 handler 抽出为顶层 switch 的 case 2，引擎路径 `m_currentControlPointsTask = 2` 直达 |
| 原生算子函数 | `IntersectCmd` / `colIntersectCmd` **完全未改动**，保持一字不动 |

```mermaid
flowchart TD
    subgraph SystemConfig「影像求交」分组
        A[复选框<br/>intersect_useEngineCheckBox]
    end
    A -->|勾选| B[prepareIntersectionResults<br/>自研引擎]
    A -->|未勾选| C[IntersectCmd / colIntersectCmd<br/>原生算子]
    B --> D[*_DOM.txt / *_DEM.txt<br/>内容完全一致]
    C --> D
```

**兼容性**：
- 原生路径无任何改动，IntersectCmd.exe 任务单、xml、信号链、`IntersectCmdPaths` 全部保持原样；
- 两种路径产出的 txt 同名、同格式、同路径，下游 `PSOrthoCmd` / `PSGcpMatchMM` 等算子零感知；
- 精度质检重构后消费者代码只存在一份（case 2），两个分支共用，避免重复维护。

**已覆盖场景**（v2.12 扩展）：智能镶嵌、影像裁切、匀色三个模块原生路径是逐对串行 `IntersectCmd`，现在引擎路径一次批量求交后手动循环触发消费者，原生 else 分支一字不动。详见下方 v2.12 章节。

**验证**：Release x64 编译、链接通过。

### v2.12：异步时序修复 + 三个新模块引擎分支（2026-11-30）

**问题**：取消复选框（走原生算子）后，控制点匹配、模型配准、正射纠正、配准纠正四个模块出现"任务数为0 / 后台进程继续跑"或类似异常。

**根因**：`IntersectCmd` / `colIntersectCmd` 是**异步**函数——内部只创建 XML 任务单、入队、起一个 `startNextTasks` 就立刻返回，真正的 PSIntersectCmd.exe 还在后台跑。算子跑完后才 emit 信号。原生路径必须**挂信号延迟触发消费者**，不能在调完 IntersectCmd 后立刻读 txt。

第一轮分支改动时，引擎路径（同步）和原生路径（异步）共用了 if/else 外面的消费者调用，导致原生路径立刻读 txt → 空任务队列。

**修复**（5 个模块）：

| 模块 | 原生消费者模式 | 修复 |
|---|---|---|
| 控制点匹配 | `connect(colintersectCmdFinished, executeMainMatching)` | 恢复备份的信号链 |
| 模型配准 | `DEM → 信号 → DOM → 信号 → emit allIntersectCmdsFinished → exemodelMatchByInter` | 恢复完整两阶段信号链（m_connectionId + id 校验） |
| 正射纠正 | `connect(intersectCmdFinished, runOrthoTasks)` | 原生分支里 connect 后再调 IntersectCmd |
| 配准纠正 | 同上 | 同上 |
| 精度质检 | 重构后 case 2 消费者正确复用 | 无需改动 |

**新增三个模块的引擎分支**：

| 模块 | 函数 | 原生结构 | 引擎 ensureIntersections 参数 |
|---|---|---|---|
| 智能镶嵌 | `ExcuteExeMuchXQMosaicX` | 逐对 `IntersectCmd(全集, 当前分片)` | `(filePaths, SmartMosaiclocalInputPaths, "SmartMosaic")` |
| 影像裁切 | `ImageCropping` | 逐对 `IntersectCmd(全集, 当前分片)` | `(filePaths, ImageCroplocalInputPaths, "Mosaic")` |
| 匀色 | `createFreeNetworkDodgingPlusFile` | 逐对 `IntersectCmd(剩余, 主影像)` | `(all, all, "Image")` — helper 里排除自身 |

三个函数的共同模式：
```cpp
processResultForIndex(i) {  // helper lambda
    读 TargetFile{i}_{type}.txt → 写 SmartMosaicList/XML/Dodging 任务单
}
if (useEngine) {
    engine.ensureIntersections(originals, refs, type);
    engine.writeLegacyLists(outputDir, indexedNaming=true, originals, type);
    for (int i = 0; i < originals.size(); ++i) processResultForIndex(i);
    emit allIntersectCmdsFinished();
} else {
    // 原生逐对 IntersectCmd + 信号链，一字不动
}
// 函数尾部 connect(allIntersectCmdsFinished, PSMosaicX/XQImageCropCmd/PSDodgingCmd 队列) 不动
```

**注意点**：
- SmartMosaic/ImageCropping 的 originals 与 references 参数**互换**（原生 `IntersectCmd(Ref=全集, Satellite=当前分片)`）；
- Dodging 引擎全对全计算会让每张影像与自身相交，helper 用路径归一化比较排除自身；
- 所有 else 分支里的原生代码保持一字不动，IntersectCmd / colIntersectCmd 源码、xml 任务单、信号链、PSIntersectCmd.exe 完全不变。

**审计覆盖**：
- 5 个模块异步时序修复 ✅
- 3 个新增模块引擎分支 ✅
- 全部原生路径未改 ✅
- Release x64 编译链接通过 ✅

---

## 功能需求：无人值守自动生产（v2.13）

**需求描述**：
- 程序启动后持续监听“无人值守.exe”所在同级目录，发现 `unattended_completed.json` 后解析、移动该文件；
- 自动创建工程（按命名规范生成工程名与全部子目录、工程配置文件）；
- 自动加载 `${input_images}` / `${dom}` / `${dem}` 数据并执行完整生产流程，无需人工干预；
- 提前完成“模型配对预处理与校验”，避免连接点匹配模块报错；
- 所有模块输出目录与运行参数保持原有逻辑，节点开关统一从生产配置文件读取；
- 全流程记录异常与阶段日志。

**JSON 结构（与现场示例一致）**：
```json
{
  "input_images": ["D:/data/a_nad.tif", "D:/data/a_mux.tif"],
  "dom": ["D:/ref/dom.tiff"],
  "dem": ["D:/ref/dem1.tif"],
  "outputpath": "D:/out"
}
```

**实现要点**：

| 环节 | 实现位置 | 说明 |
|---|---|---|
| 监听/解析/移动 | 新增 `UnattendedMonitor.h/.cpp` | `QFileSystemWatcher` + `QTimer` 双保险；文件大小连续 2 次一致且可独占打开才解析；解析成功后剪切到 `outputpath`（重名追加时间戳，跨盘复制后删除） |
| 配置 | `bin/config/systemConfig/unattended.ini` | `[Monitor]` 监听目录/文件名/轮询；`[Job]` 未配对策略、删中间数据、重复纠正、超时；`[Flow]` 11 个节点开关 |
| 建工程 | `IMAGEPS::createProjectInternal`（从 `newProActionSlot` 抽出） | 菜单弹框路径行为不变，无人值守直接调用；工程名 `<首幅影像类型>_<yyyyMMdd_HHmmss>`，落盘 `outputpath/<工程名>/` |
| 数据加载 | `IMAGEPS::addSatelliteImagesToList` / `addReferenceImagesToList` | 与原右键菜单逻辑一致（筛选RPC、表格填充、SmartMosaic同步、影像显示），无弹框 |
| 模型配对预处理 | `DataModelConfig::buildMatchModelPairing` + `parseSatModelMakerCmdout` | 同步执行 `PSSatModelMakerCmd.exe`，解析 `SatModelMakerCmdout.xml`，校验模型数>0 与未配对影像，生成 `MatchModel.xml`；失败即刻中止，不进入连接点匹配 |
| 节点开关 | `SystemConfig::applyProductionFlowSwitches` | 复用 `handlewidgetRightClick` 的使能/图标切换，避免重复维护；`SmartMosaic` 映射为镶嵌模式标记 |
| 流程启动 | `IMAGEPS::runUnattendedJob` | 复用 `OrthoRectificationFusion` 信号链；`OrthoRectificationFusionflag=true` 跳过模块前的参数确认弹窗 |
| 弹窗旁路 | `m_unattendedMode` | 屏蔽：影像生产确认、删除中间数据询问、已有纠正成果重做询问、金字塔空输入、无匹配模型、互斥锁占用警告 |
| 结束处理 | `IMAGEPS::finishUnattendedJob` → `UnattendedMonitor::onJobFinished` | 保留窗口、回到待命；运行中再次落盘的任务在本次结束后自动接续 |

**日志**：
- 监视阶段：`bin/config/unattendedLog/unattended_YYYYMMDD.log`（接收/解析/移动/失败原因）；
- 工程阶段：`PROJECT_LOG_INFO/WARNING/ERROR` 写入工程日志，含节点开关、配对结果、流程开始/结束。

**验证用例**：
1. 正常 12 景+DOM+DEM → 建工程 → 配对成功 → 全流程完成；
2. `dem` 为空 → 正射纠正阶段失败并记录阶段；
3. `input_images` 为空 → 解析后立即失败，文件重命名为 `*.parseFailed_*`；
4. 配对后仍有影像未入模型 → `UnmatchedImagePolicy=abort` 中止 / `warn` 告警继续；
5. 运行中再次落盘 → 排队，上一任务结束后自动执行。

**补充（2026-12-03 晚）**：
- **自动投影带彻底废弃自拼 WKT 方案**，改为 100% 复用 SetOrthoInfo 预定义表路径，保证下游识别一致：
  1. `SetOrthoInfo.h`：`tranData` 从 private 改为 public；`findCoordinateSystem` / `findUTMCoordinateSystem` 新增非 UI 依赖的公开重载（degreeType/hasZoneNumber 由外部显式传入，不再从 comboBox 取值）；原私有签名保留，内部调公开版（UI 槽函数不受影响）。
  2. `SetOrthoInfo.cpp`：两个 find 函数拆成"公开实现（无 UI 依赖）+ 私有薄封装（从 UI 取值后调公开版）"结构，匹配逻辑原样不变。
  3. `IMAGEPS::runUnattendedJob`：删掉自拼 WKT 代码块，改为遍历 `inputImages` → `SetOrthoInfoWidget->findCoordinateSystem(coordType, path, degreeType, hasZoneNumber)` / `findUTMCoordinateSystem("UTM", path)` → 从返回的 `PredefineData.PROJCS` 取 WKT；多景影像走多数投票；coordType 映射：projTypeIdx=0→"China2000", 1→"wgs84TM", 2→"UTM"；写入键不变 `systemConfig.ini → NormalCorrect.resultProjWkt`。
  4. `SystemConfig::computeAutoZoneProjection`：整段删除（约 160 行），头文件声明同步移除；注释说明废弃原因。
- **RPC-only 影像**：Corners 在 IMAGEPS 加载影像时由 RPC/geoTransform 双路径预填充进 `s_imageMetadata`，`getImageMetadata` 直接读缓存——SetOrthoInfo 的 find 不需要自己再 GDAL 取 geoTransform，RPC-only 也能跑通。
- 编译通过 Release x64（2026/12/03 11:39:35）。

**注意点**：
- 不修改任何模块原有输出目录规则；
- 原有右键菜单、菜单建工程、人工一键生产路径保持不变；
- 新增文件均已注册到 `IMAGEPS.vcxproj` / `.filters`，编码为 UTF-8 BOM。

**补充（2026-12-03）**：
- **UI 整合**：无人值守全部设置从 `unattended.ini` 迁入生产配置页 `unattended_Page`（SystemConfig.ui）。页面含 3 个 QGroupBox：
  1. **纠正成果投影属性**：自动计算投影带开关 + 投影类型 CGCS2000/WGS84/UTM + 3度/6度分带 + 带号开关；
  2. **任务策略**：未匹配影像策略 abort/warn + 模型配对超时 + 删除中间数据 + 重做纠正；
  3. **流程节点开关**：11 个 checkbox 覆盖全部生产节点（常规/智能镶嵌分两项）。
  控件名统一前缀 `unattended_`（如 `unattended_autoZoneCheckBox`），`autoZoneCheckBox` 勾选态驱动 3 个下拉 + 3 个 label enable/disable（SystemConfig 构造中 QCheckBox::toggled 槽）。
- **配置持久化**：`saveSettings/loadSettings` 追加 `Unattended` 组（systemConfig.ini），包含 19 个键。
- **自动计算投影带**：新增 SystemConfig 成员函数 `computeAutoZoneProjection(...)`，在 `runUnattendedJob` 内于"加载数据后、模型配对前"调用。逻辑：
  - 遍历影像取中心经纬度（已投影坐标 inverse 回 WGS84，地理坐标直接用），求所有影像的平均中心经线；
  - 3度分带 `zone = round(lon/3)`, `centralMeridian = zone*3`；6度分带 `zone = floor((lon+180)/6)+1`, `centralMeridian = zone*6 - 180`；
  - CGCS2000/WGS84 用 Transverse_Mercator，UTM 用统一 WGS84/UTM 模板 scale_factor=0.9996；
  - 生成完整 PROJCS WKT 写入 `systemConfig.ini → NormalCorrect.resultProjWkt`，`OrthoRectificationFusion` 读取即生效；
  - 带带号时 WKT 名加下划线带号（如 `CGCS2000_30 / Transverse Mercator`），带号开关不影响参数本身。
- `saveSettings/loadSettings` 从 SystemConfig 私有区提升到 public（供 IMAGEPS 在无人值守启动前强制刷新 UI 上的 Unattended 组到 ini）。
- 无人值守参数读取路径：全部从 UI（SystemConfig 现有实例）读，不再读 `unattended.ini`（`unattended.ini` 仅保留 Monitor 段用于监听配置）。
- 编译通过 Release x64（2026/12/03 10:46:17）。

---

## v2.14 无人值守流程三处阻塞/失效问题修复（2026-12-03）

### 问题1：建工程后弹出"工程保存成功"阻塞流程
- 根因：`IMAGEPS::saveProActionSlot()` 末尾无条件 `QMessageBox::information(this,"Success","工程保存成功")`；无人值守步骤3会调用它。
- 修复：以 `m_unattendedMode` 判断，无人值守时不弹该成功框；同函数内两处保存失败警告框也改为只写日志（`PROJECT_LOG_WARNING`），避免任何模态阻塞。
- 位置：`IMAGEPS.cpp` → `saveProActionSlot()`。

### 问题2：勾选"自动计算投影带"但纠正环节未生效
- 根因：计算结果原先写入 `systemConfig.ini → NormalCorrect.resultProjWkt`，但该键**全工程无任何消费者**；纠正模块真正读取的是 `projectdir/ortho_settings.ini` 中**按影像基础文件名分组**的配置（`checkbox`/`AutoCalProj`/`GSDX`/`GSDY`/`wktHCS`），经 `SetOrthoInfoConfig->getFileConfigInfo()` 注入 `Ortho/PSOrthoCmd_*.xml` 的 `RectifyPara.wktHCS`。
- 修复：
  1. `runUnattendedJob` 自动投影带计算后，逐景把匹配到的 `PredefineData.PROJCS` 写入 `projectdir/ortho_settings.ini`：
     `checkBox=true`、`comboBox=bandModeIdx`、`comboBox_2=withZone`、`comboBox_3=projTypeIdx`、`AutoCalProj`/`wktHCS=WKT`。
  2. 删除原先写入 `systemConfig.ini` 死键的逻辑。
  3. `SystemConfig.cpp` 4 处纠正任务单生成处补健壮性保护：`GSDX/GSDY` 在配置中为空时保留原有默认值，不被 `toDouble()` 覆盖成 0（仅写投影不写 GSD 时不会破坏分辨率）。

### 问题3：流程结束后未还原无人值守期间的临时状态
- 根因：`finishUnattendedJob` 只置 `OrthoRectificationFusionflag=false`，未退出无人值守模式，也未还原节点开关。
- 修复：
  1. `SystemConfig::applyProductionFlowSwitches` 首次调用时备份各流程节点使能状态与 `m_flagMosaic`（`m_flowSwitchBackup/m_flagMosaicBackup/m_flowSwitchBackupValid`）。
  2. 新增 `SystemConfig::restoreProductionFlowSwitches()`，复用 `handlewidgetRightClick` 还原节点使能与镶嵌模式图标。
  3. `finishUnattendedJob`（成功/失败均执行）：还原节点状态 → `setUnattendedMode(false)`（恢复关键确认弹窗）→ `setUnattendedPolicy(false,true)` → `m_unattendedMode=false`，日志记录"无人值守模式已退出"。
- 备份在还原后清空，下一条任务重新按当时状态备份，多任务连续执行不受影响。

### 验证
- Release x64 编译通过（IMAGEPS.exe 2026/12/03 14:13:16）。
- 预期：无人值守全程无模态弹窗；`ortho_settings.ini` 每景分组含 AutoCalProj；任务结束后流程节点恢复原状态、弹窗恢复。

---

## v2.15 无人值守全链路弹窗复查（2026-12-03）

### 复查方法
用脚本扫描 IMAGEPS.cpp / SystemConfig.cpp / DataModelConfig.cpp / SetOrthoInfo.cpp / UnattendedMonitor.cpp 中所有 `QMessageBox::*`、`QInputDialog`、`.exec()`，定位外层函数，逐个人工确认是否在无人值守调用链上。

### 新发现并修复的阻塞点

**A. 模块设置页等待（最严重）**
- 现象：`SystemConfig` 中 9 处 `if (!m_imagePS->getWorkProcessflag()) { showFunctionAndWait(...) }`，而 `setWorkProcessflag(true)` 全工程从未调用 → 每个流程节点（金字塔/连接点/控制点/平差/纠正/融合/真彩色/匀色/镶嵌等）都会弹出配置页并 `exec()` 等待人工点"确定"。
- 修复：全部改为 `if (!getWorkProcessflag() && !m_unattendedMode)`；`真彩色转换` 处的复合条件同样追加 `&& !m_unattendedMode`。

**B. "成果已存在，是否重新处理"确认框（9 处）**
- 位置：影像融合、真彩色转换、匀色、影像镶嵌、智能镶嵌、快速镶嵌、SAR滤波、缩略图、云检、控制点匹配、模型配准。
- 修复：无人值守时按 `m_unattendedReOrthoExisting`（配置项"已有纠正成果时重新纠正"）自动 Yes/No，人工模式保持原弹窗。

**C. 保存工程链路的错误提示框（10 处）**
- `writeSatImageXml` / `writeCreatePydImageXml` / `writeOutByteImageXml` / `writeDodgingImageXml` / `writeMosaicImageXml` / `writeAbsPositPrecCheckImageXml` / `writeCLDImageImageXml` / `writeImageXml` / `writeRegisterRectifyImageXml` 的 `critical` 与 7 处"请先创建或打开工程"`warning`，全部加 `if (!m_unattendedMode)` 保护（失败原因仍由日志记录）。

### 复查结论（确认无需修改）
- `IMAGEPS::showConfirmationDialog` 已有 `if (m_unattendedMode) return true;`；
- `OrthoRectificationFusion` 的删除中间数据、重复成果、无匹配模型提示均已保护；
- `tryLockFunction` 的"已有任务运行"提示已保护；
- `runReferenceImageIntersect`、`on_actionOpenImageShow`、`setConfiguration`、`okButtonSlot`、真彩色模板导入导出、自定义流程等仅由右键菜单/人工操作触发，不在无人值守链路。

### 验证
- Release x64 编译通过（IMAGEPS.exe 2026/12/03 14:22:47）。
- 预期：从建工程到镶嵌结束，全流程无任何模态弹窗；每一步输出目录仍按原规则生成。

---

## v2.16 无人值守：ortho_settings.ini 未生成 + 打开界面白屏（2026-12-03）

### 问题1：建工程后 `ortho_settings.ini` 没生成
- 现场日志证据（`<工程目录>/<工程名>_*.log`）：
  - `16:40:39.117 自动投影带：影像未匹配到预定义坐标系，跳过`（4 景全部跳过）
  - `16:40:45.534 xxx.tiff 开始计算边界坐标....`（影像范围算子这时才完成）
- 根因：`addSatelliteImagesToList` 里 `processImageWithOperator_test` 只是**异步启动** `PSImageRangeCmd`，紧接着调用的 `setGeoreferenceFromXMLAndRPC` 因 `Temp/ImageInfo/*.xml` 还不存在，在第一个缺失文件处直接 `return false` → `s_imageMetadata` 为空 → `getImageMetadata` 返回 nullptr → `findCoordinateSystem` 全部匹配失败 → `imageWktMap` 为空 → 不写 `ortho_settings.ini`（只留一条 warning）。与投影表匹配逻辑、勾选状态无关。
- 修复：
  1. 新增 `IMAGEPS::waitForImageInfoReady(imagePaths, timeoutMs)`：轮询 `Temp/ImageInfo/<影像名>.xml` + `.moni`，等待期间 `processEvents(ExcludeUserInputEvents)`，默认超时 10 分钟；
  2. `runUnattendedJob` 在自动投影带计算前先等待，再**逐景** `setGeoreferenceFromXMLAndRPC`（幂等，单景失败不影响其他景）；
  3. 删除 `addSatelliteImagesToList` 中提前调用的 `setGeoreferenceFromXMLAndRPC`（彼时必然失败）；
  4. `ortho_settings.ini` 写入后校验文件是否落盘，成功/失败都写工程日志与运行日志。

### 问题2：无人值守自动建工程打开界面时白屏卡住
- 根因：`IMAGEPS_InfoWindow::onUnattendedJobReady` 在 `showMaximized()` 之后**立刻同步**执行 `runUnattendedJob`（建目录、写几十个 XML、GDAL 打开影像、模型配对等），GUI 线程长时间不回事件循环，窗口首帧画不出来 → 白屏/未响应；流程启动后才一次性重绘，看起来"卡一下才正常"。
- 修复：
  1. `showMaximized()` + `raise()/activateWindow()` 后用 `QTimer::singleShot(0, window, ...)` 延迟启动 `runUnattendedJob`，先让窗口完成首次绘制；
  2. `runUnattendedJob` 在建工程、加载数据、保存工程配置、等待影像范围计算、模型配对等阶段间调用 `QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents)`，保持窗口重绘且不处理用户输入（避免流程重入）。

### 验证
- Release x64 编译通过（IMAGEPS.exe）。
- 预期：
  1. 4 景测试影像在影像范围计算完成后自动匹配投影带，`<工程目录>_Project/ortho_settings.ini` 生成，每景分组含 `checkBox=true`、`AutoCalProj`、`wktHCS`；
  2. 无人值守新建的工程窗口先正常显示界面，不再白屏卡死；
  3. 人工操作路径（右键建工程/一键生产/纠正设置）行为不变。

---

## v2.17 无人值守窗口闪现"地球背景欢迎页"（2026-12-03）

- 现象：无人值守自动创建工程并打开窗口时，先出现一帧地球/卫星背景页（仅菜单栏可见），随后才切到正常工作界面。该背景页即 `IMAGEPS::showWorld()` 加载 `bin/resource/mainWindowBackgroundImage/world.png` 的旧欢迎页（同时会隐藏 centralWidget、限制菜单）。
- 根因：`IMAGEPS` 构造函数 → `initWidget()` 里无条件 `showWorld()`；无人值守窗口 `showMaximized()` 后首帧就是该欢迎页，等 `runUnattendedJob → createProjectInternal → closeWorldShow()` 才清图并显示工作界面。
- 修复（最小改动）：
  1. `IMAGEPS.h/.cpp`：新增静态标记 `s_skipWorldPage` 与公开静态方法 `setSkipWorldPage(bool)`；`initWidget()` 中 `if (!s_skipWorldPage) showWorld();`。
  2. `IMAGEPS_InfoWindow::onUnattendedJobReady`：在 `new IMAGEPS()` 前 `setSkipWorldPage(true)`，构造后立即复位为 `false`，只影响无人值守窗口。
  3. 附带收益：跳过 12MB `world.png` 的加载与 2 倍平滑缩放，窗口创建更快、更不容易卡顿。
- 人工路径不受影响：菜单/右键"新建工程"等仍按原逻辑显示欢迎页，建工程后由 `closeWorldShow()` 切到工作界面。

### 验证
- Release x64 编译通过。
- 预期：无人值守打开窗口直接呈现工作界面（centralWidget 可见），不再闪现地球背景页。

---

## v2.18 无人值守监听生命周期与人工终止复位（2026-12-03）

### 需求1：仅在打开“无人值守.exe”时监听，关闭后停止
- 原逻辑：`IMAGEPS_InfoWindow` 构造时立即 `UnattendedMonitor::start()`，主程序启动后就一直监听目录。
- 修改：
  1. `FileDecompression` 为“无人值守.exe”的 `QProcess` 增加 `started/finished/errorOccurred(FailedToStart)` 信号转发；
  2. `IMAGEPS_InfoWindow` 统计当前无人值守进程数，第一个进程启动时 `start()`，最后一个进程退出时 `stop()`；
  3. `UnattendedMonitor` 新增 `m_started` 和 `stop()`，停止定时器、移除目录 watcher、清理文件稳定性采样；`pollFile()` 在未启动状态下直接返回；
  4. 停止监听只停止发现新任务，不强制中断已经在执行的生产任务。

### 需求2：手动“终止当前任务”后恢复正常状态
- 原逻辑：`killAllProcesses(true)` 只杀进程、清进度条；无人值守窗口仍保持 `m_unattendedMode=true`，监视器的 `m_running` 也不会复位，后续任务无法继续接收。
- 修改：人工确认终止并完成进程清理后，如果当前是无人值守任务，调用 `finishUnattendedJob(false, "用户手动终止当前任务")`，统一恢复生产节点开关、交互弹窗、无人值守策略和运行标志，并通知监视器回到待命状态。
- 点击“否”取消终止时不做任何状态复位；普通人工任务不触发无人值守结束上报。

### 验证
- Release x64 编译通过。
- 预期：
  1. 只启动 IMAGEPS 主程序时不写“监听已启动”日志；打开无人值守.exe 后启动监听，关闭后写“监听已停止”；
  2. 无人值守任务运行中点击“终止当前任务”并确认，进程被杀、进度条隐藏、无人值守模式退出，可继续处理下一条任务；
  3. 普通工程手动终止任务的行为保持不变。

---

## v2.19 无人值守自动投影带：按卫星类型写入成果分辨率（2026-12-04）

### 需求
在自动计算投影带完成后，根据卫星类型匹配 `bin/config/SrcDataParseGeoXMLConfig/UnattendedResolution.csv` 中的分辨率，与投影信息一起写入 `ortho_settings.ini`；未匹配时使用生产配置默认分辨率。

### 数据与字段对应关系
- CSV 每行格式：`'卫星类型', '多光谱分辨率', '全色分辨率'`（如 `'GF2', '3.2', '0.8'`，GF-2 多光谱 3.2m / 全色 0.8m）。
- 生产配置默认值：`SystemConfig::ui.lineEdit_12`（全色成果分辨率，默认 0.5）、`lineEdit_13`（多光谱成果分辨率，默认 2.0）。
- 与正射纠正模块（`SystemConfig` 生成 OrthoRectify 任务单）保持一致：
  - PAN 影像：`GSDX = GSDY = 全色分辨率`；
  - MSS/其他影像：`GSDX = GSDY = 多光谱分辨率`；
  - 写入 `ortho_settings.ini` 的 `GSDX/GSDY` 后，`SetOrthoInfo::getFileConfigInfo()` 会返回该值，纠正模块优先使用，不再回退默认值。

### 实现
1. `IMAGEPS` 新增私有成员函数 `loadUnattendedResolutionMap()`：读取 CSV，去掉引号/空白，卫星类型统一大写（`getImagetype` 返回小写也能匹配），非法行跳过，返回 `类型 -> <多光谱, 全色>`。
2. `runUnattendedJob` 自动投影带写盘阶段：
   - 卫星类型用 `getImagetype()`（与列表“卫星类型”列同源：RPB satId 优先、否则文件名前缀，DP0→JL）；
   - 影像类型用 `systemConfig->getTiffImageType()` 区分 PAN / MSS；
   - 匹配成功写 CSV 分辨率，失败写生产配置默认分辨率；
   - 每个影像分组同时写 `checkBox/comboBox/comboBox_2/comboBox_3/AutoCalProj/wktHCS/GSDX/GSDY`；
   - 分辨率非法（≤0）时不写 GSD 字段，由纠正模块自行回退默认值，并记 warning。
3. 投影计算逻辑未改动；匹配与写盘只发生在原有写 ini 的循环内。

### 验证
- Release x64 编译通过。
- CSV 解析自测：37 条有效记录，0 条格式异常；`ZY1E→(多光谱8, 全色2)`、`GF2→(3.2, 0.8)`、`WV03→(2, 0.5)`。
- 预期用例：

| 影像 | 卫星类型 | 影像类型 | 写入 GSDX=GSDY |
|---|---|---|---|
| ZY1E_..._MUX | ZY1E | MSS | 8 |
| ZY1E_..._PAN | ZY1E | PAN | 2 |
| GF2_..._MUX | GF2 | MSS | 3.2 |
| GF2_..._PAN | GF2 | PAN | 0.8 |
| QQ9X_..._MUX（表中不存在） | QQ9X | MSS | 2（生产配置默认多光谱） |
| QQ9X_..._PAN（表中不存在） | QQ9X | PAN | 0.5（生产配置默认全色） |

---

## v2.20 无人值守：分辨率写入与自动投影带解耦、字段顺序对齐（2026-12-04）

### 反馈问题
1. 人工保存的 `ortho_settings.ini` 本来就含 `GSDX/GSDY`，新逻辑只在自动投影带分支里写，导致同一文件中字段位置不一致；
2. 分辨率应与是否开启自动计算投影带无关，始终使用该分辨率。

### 根因与修改
- 原实现把“写分辨率”塞在 `if (autoZoneOn && imageWktMap 非空)` 里，且插入顺序为 `checkBox → ... → AutoCalProj → wktHCS → GSDX → GSDY`，与人工保存（`SetOrthoInfo::saveAllSettingsToFile`：`GSDX → GSDY → wktHCS → checkBox → comboBox → comboBox_2 → comboBox_3 → AutoCalProj`）不一致。
- 修改：
  1. 抽出私有成员函数 `writeUnattendedOrthoSettings()`（[IMAGEPS.cpp#L3120](file:///d:/IMAGEPS_DESKTOP/IMAGEPS/IMAGEPS/IMAGEPS.cpp#L3120)），**无论 autoZone 开关与否都会执行**；
  2. 逐景先写 `GSDX/GSDY`（按卫星类型查 `UnattendedResolution.csv`，查不到用生产配置 `lineEdit_12/13` 默认值），再在“该景自动投影命中”时写 `wktHCS/checkBox/comboBox/comboBox_2/comboBox_3/AutoCalProj`；
  3. 未开启自动投影带或该景未命中投影时，**不触碰**投影相关字段，保留人工已有配置，只补充/更新分辨率；
  4. 投影匹配逻辑本身未改动，`imageWktMap` 仅为写盘时提供数据。

### 预期文件形态（新建分组）
```
[影像基础名]
GSDX=2
GSDY=2
wktHCS="..."
checkBox=true
comboBox=0
comboBox_2=0
comboBox_3=0
AutoCalProj="..."
```
关闭自动投影带时同一分组仅写 `GSDX/GSDY`，其余键保持原值/不生成。

### 验证
- Release x64 编译通过。
- 用例：

| 场景 | 预期 |
|---|---|
| 自动投影带开 + ZY1E PAN | GSDX=GSDY=2，且 AutoCalProj/wktHCS/checkBox 等齐全 |
| 自动投影带关 + ZY1E PAN | 仅写 GSDX=GSDY=2，不动投影字段 |
| 自动投影带关 + 人工已配置的工程 | 原字段位置/内容不变，仅更新分辨率 |
| 卫星类型不在 CSV | 写生产配置默认全色/多光谱分辨率并记 warning |

---

## v2.21 无人值守：到达即归档 + 串行任务队列（2026-12-04）

### 问题
任务执行期间外部再次写入同名 `unattended_completed.json`，会覆盖监听目录里的前一份，导致前一个任务丢失。

### 方案（已确认采用 A）
1. **认领段**（任务执行中也运行）：文件大小稳定且可独占打开后，立即改名归档到 `<监听目录>/pending/unattended_completed_yyyyMMdd_HHmmss_zzz.json`，再进入待处理队列；
2. **执行段**（仅空闲时）：按归档文件名（含时间戳）排序取最早一个 → 解析 → 剪切移动到 `outputpath` → `jobReady` 通知主界面；
3. 任务结束（成功/失败/手动终止）后 `m_running=false`，立即再轮询，继续下一个；
4. `start()` 时扫描 `pending/`，恢复上次未处理任务（断电/重启可续跑）；
5. 解析/移动失败的文件改名到监听目录根：`*.parseFailed_时间.json` / `*.moveFailed_时间.json`，不再重试，队列继续；
6. `stop()` 清空内存队列但不删磁盘文件，下次启动重新扫描。

### 影响与注意
- 任务仍**串行执行**，一次只开一个生产窗口，不增加并发资源压力；
- 完成标记 json 迁入 `outputpath` 时保留归档名（带时间戳），不再固定为 `unattended_completed.json`；
- 监听目录会新增 `pending/` 子目录，长期运行需按需清理已处理记录；
- 极端情况下（两次写入间隔 < 2 个轮询周期）仍可能覆盖，根治需上游改为唯一文件名。

### 验证
- Release x64 编译通过。
- 用例：

| 场景 | 预期 |
|---|---|
| 任务执行中写入 1 个新 json | 被认领到 pending，当前任务结束后自动执行 |
| 任务执行中连续写入 2 个 json | 间隔 ≥ 2 个轮询周期时两份都入队、依次执行，不丢 |
| 无人值守.exe 关闭再打开 | pending 中未处理任务继续执行 |
| json 内容非法 | 改名为 `*.parseFailed_*`，继续处理下一个 |
| 文件仍在写入 | 不进队列，等稳定后再认领 |

---

*文档版本：v2.21*
*最后更新：2026-12-04*

---

## v2.22 业务模块输出成果/任务单命名统一（2026-12-08）

### 需求
所有业务模块的输出成果文件与任务单，统一按“对应影像名”命名；多影像聚合模块保持固定名；历史工程读取端兼容旧名。

### 命名规则
| 类别 | 规则 |
|---|---|
| 单影像成果 | `<影像名>.<输出格式扩展名>`（正射/配准/融合/真彩色/匀色/滤波/投影/格式转换/缩略图/金字塔，原本已符合，本次固化） |
| 每影像任务单 | `<影像名>.xml`（**不带模块标识**） |
| 求交任务单 | `<影像名>_DOM.xml` / `<影像名>_DEM.xml`（`_DOM/_DEM` 为数据类型，避免同目录冲突） |
| 求交清单 | `<影像名>_DOM.txt` / `<影像名>_DEM.txt`（原 `TargetFile<n>_DOM/DEM.txt`） |
| 多影像聚合 | 保持固定名：`mosaic`、`QuickMosaic`、`SmartMosaic[_n]`、`PSImageCropCmd_*`、`PSMapSpitCmd.xml`、`FreeNetwork_PSDodgingCmd_plus.xml` |
| 云检掩膜 | 保留 `<影像名>_cld.tif`（输出名由 CLDKNL.exe 决定，且 `_cld` 是全局影像过滤标识） |
| 平差/中间文件 | `PSBundle.tie/.gcp`、`NewRPCs/*`、`TargetFile<n>_Image.txt`、`TargetFile<n>_Mosaic.txt` 不改 |

### 新增公共函数（PublicFunctions.h/.cpp）
- `buildImageOutputPath(dir, imagePath, suffix, ext)`：统一拼接 `<dir>/<影像名><suffix><ext>`
- `resolveImageOutputPath(dir, imagePath, suffix, ext, legacyFileName)`：新名优先，未命中回退旧名（历史工程兼容）

### 新增同名冲突保护（SystemConfig）
`checkDuplicateImageNames(images, moduleTitle)`：去扩展名后同名会导致成果互相覆盖；手动模式弹窗提示、无人值守写错误日志，**跳过重复项继续处理其余影像**。已接入：正射纠正、配准纠正、真彩色转换、影像匀色、投影转换、格式转换、SAR 影像滤波。

### 修改位置
| 文件 | 位置 | 内容 |
|---|---|---|
| `ImageIntersectEngine.cpp` | `writeLegacyLists` | 清单统一按影像名生成，不再用 `TargetFile<n>` |
| `SystemConfig.cpp` | 7526 / 7714 / 7935 / 8121 | `PSOrthoCmd_<i>.xml` → `<影像名>.xml` |
| `SystemConfig.cpp` | 8485 | `PSFusionCmd<i>.xml` → `<影像名>.xml` |
| `SystemConfig.cpp` | 8767 | `PSImageOutByteCmd<i>.xml` → `<影像名>.xml` |
| `SystemConfig.cpp` | 13342 | `control_PSDodgingCmd<i>.xml` → `<影像名>.xml` |
| `SystemConfig.cpp` | 14256 | `FreeNetwork_DodgingCmd<i>.xml` → `<影像名>.xml` |
| `SystemConfig.cpp` | 3476 / 3513 / 3489 | 求交清单与任务单改为影像名 |
| `SystemConfig.cpp` | 3629 | 修复 DOM 分支 `task.outfilename` 误写 `_DEM` |
| `SystemConfig.cpp` | 5003 / 5096 / 5131 / 7421 / 7834 / 10700 / 10790 / 10817 | 清单读取改为兼容查找（新名→旧名回退） |

### 兼容策略
- 历史工程不迁移、不移动文件；读取端先找新名，找不到再找 `TargetFile<n>_DOM/DEM.txt`。
- `.moni` / `.log` 由任务单文件名推导，任务单改名后自动跟随，无需额外修改。
- 云检掩膜保留 `_cld`，`IMAGEPS::filterImageFiles` 的过滤逻辑不变。

### 验证要点
| 场景 | 预期 |
|---|---|
| 正射 5 幅批量 | 5 组 `<影像名>.tif` + `<影像名>.xml/.moni/.log`，无 `PSOrthoCmd_0.xml` |
| 正射→融合→匀色→镶嵌链路 | 各环节按文件名匹配到上一环节成果，镶嵌仍为 `mosaic.tif` |
| 求交清单 | 生成 `<影像名>_DEM.txt`；旧工程仍能读到 `TargetFile0_DEM.txt` |
| 同名影像（不同目录） | 弹窗提示并跳过重复项，不静默覆盖 |
| 云检 | `<影像名>_cld.tif` 不变，掩膜不进入影像列表 |

### 注意
- 影像融合的模型列表来自 `SatModelMakerCmdout.xml`，同名冲突保护未接入该处（模型配对阶段会先报错）。
- 所有 `.cpp/.h` 保持 UTF-8 BOM 编码。

---

## v2.23 无人值守配置页精简 + 星源分辨率可视化配置（2026-12-08）

### 需求
1. 无人值守页删除"任务策略"配置，只保留"生产结束后删除中间处理数据"；未匹配到模型的影像固定终止任务；
2. 无人值守页展示 `bin/config/SrcDataParseGeoXMLConfig/UnattendedResolution.csv` 里的星源与多光谱/全色分辨率，支持修改、添加。

### 实现
| 文件 | 位置 | 内容 |
|---|---|---|
| `SystemConfig.ui` | `unattended_Page` | "任务策略"改为"任务设置"：仅保留删除中间数据勾选 + 固定策略提示标签；删除未匹配策略下拉框、模型配对超时 SpinBox、重复纠正勾选；新增"星源分辨率配置"分组（三列 QTableWidget + 添加星源 / 删除选中 + 提示标签） |
| `SystemConfig.h` | 私有区 | 新增 `unattendedResolutionCsvPath / initUnattendedResolutionTable / loadUnattendedResolutionTable / saveUnattendedResolutionTable` |
| `SystemConfig.cpp` | 构造函数 | 先 `initUnattendedResolutionTable()`（隐藏行号、3 列自适应）再 `loadSettings()` |
| `SystemConfig.cpp` | `connects()` | 添加星源：末尾插空行并进入编辑；删除选中：自底向上删行，避免行号错位 |
| `SystemConfig.cpp` | `saveSettings()` | 去掉 `unmatchedPolicy/modelTimeout/reOrthoExisting` 三个键并 `settings.remove()` 清理历史遗留键；末尾调用 `saveUnattendedResolutionTable()` |
| `SystemConfig.cpp` | `loadSettings()` | 去掉三个已删控件的读写；末尾 `loadUnattendedResolutionTable()`（取消按钮回滚同样走这里） |
| `IMAGEPS.cpp` | `runUnattendedJob()` | 策略固化：`timeoutMin = 120`、`reOrthoExisting = true`；未匹配影像一律 `finishUnattendedJob(false)` 终止，不再判断 abort/warn |

### 星源分辨率表读写规则
- 路径 `../bin/config/SrcDataParseGeoXMLConfig/UnattendedResolution.csv`，与 `IMAGEPS::writeUnattendedOrthoSettings` 读的是同一文件（改表即改无人值守成果分辨率来源）；
- 读取：去 `'`/`"`、星源统一大写，空行与 `#`、`//` 注释行跳过；
- 写入：格式 `'星源', '多光谱', '全色'`，CRLF 换行、末尾无多余空行；星源为空或分辨率非正数的行忽略；
- 保存时机：点"确定"/"应用"（`saveSettings()`）；无人值守任务启动前也会写回一次。

### 验证用例
| 输入 | 预期 |
|---|---|
| 打开无人值守页 | 表格列出 37 个星源（`GF1B/8/2`、`WV03/2/0.5` 等），并显示"未匹配到模型的影像：默认终止任务" |
| 改 GF1B 多光谱 8→7.5 后确定 | CSV 第 1 行变 `'GF1B', '7.5', '2'`；无人值守写 `ortho_settings.ini` 时多光谱取 7.5 |
| 添加星源 TEST01 / 1.5 / 0.4 | CSV 末尾追加 `'TEST01', '1.5', '0.4'` |
| 某行多光谱留空 / 0 / abc | 该行保存时被忽略，其余行不受影响 |
| 无人值守配对后仍有影像未入模型 | 任务直接终止并记录"模型配对校验未通过" |
| 点"取消" | 表格与 ini 回滚到已保存状态 |

### 注意
- 表格数据在 SystemConfig 构造时载入内存，`saveSettings()` 会整表回写 CSV；外部直接改 CSV 后需重启软件（或取消再打开配置页）才生效；
- Release x64 编译通过（IMAGEPS.exe 2026/12/08 18:13）。

---

## v2.24 无人值守进程监听从 FileDecompression 迁移到 IMAGEPS_InfoWindow（2026-12-09）

### 背景
无人值守.exe 的启动按钮已经在 IMAGEPS_InfoWindow 主界面上，FileDecompression 里的 `ui.unattended_btn / unattended_btnf` 变成了遗留 UI；进程生命周期监听（started/finished/errorOccurred）之前放在 FileDecompression 里通过两个 signal 转发到 InfoWindow，链路绕且 FileDecompression 不再负责起无人值守.exe。

### 改动清单
| 文件 | 位置 | 内容 |
|---|---|---|
| `FileDecompression.h` | signals 区 | 删掉 `unattendedProcessStarted()` / `unattendedProcessFinished()` 两个 signal（以及注释） |
| `FileDecompression.cpp::initWidget()` | `buttonGroup_model` | 删掉 `ui.unattended_btn` |
| `FileDecompression.cpp::connects()` | `m_toolConnections` | 删掉 `{"无人值守.exe", {ui.unattended_btn, ui.unattended_btnf}}` 条目 |
| `FileDecompression.cpp::connects()` | 进程起启逻辑 | 删掉 `if (it.key() == "无人值守.exe")` 整个分支（里面 connect QProcess 的 started/finished/errorOccurred 并 emit 上面两个 signal） |
| `IMAGEPS_InfoWindow.cpp::构造函数` | 末尾 | 删掉 connect FileDec signal 的 10 行（`++m_unattendedProcessCount / m_unattendedMonitor->start()/stop()` 那段） |
| `IMAGEPS_InfoWindow.h` | private 区 | 新增私有函数 `attachUnattendedProcessWatch(QProcess* process)` |
| `IMAGEPS_InfoWindow.cpp` | 新增 | 实现 `attachUnattendedProcessWatch`：给 QProcess 绑定 started/finished/errorOccurred 监听，直接操作 `m_unattendedProcessCount` 和 `m_unattendedMonitor` |
| `IMAGEPS_InfoWindow.cpp::startToolProcess` | `process->start(toolPath)` 前 | toolName == "无人值守.exe" 时调 `attachUnattendedProcessWatch` |
| `IMAGEPS_InfoWindow.cpp::connectButtonToTool` | `process->start(fullToolPath)` 前 | 同上 |

### 不变项
- FileDec 这个 QDialog 实例**仍然保留**——它的另外两个按钮（"影像解压缩工具.exe"、"定时解压缩.exe"）正常工作，并且 InfoWindow 在 menu 里 `FileDec->show()` 打开它；
- FileDecompression.ui 里的 `ui.unattended_btn / ui.unattended_btnf` **暂时保留**（UI 层占位但代码侧不再 connect），等下次统一清理 UI 时再删；
- `m_unattendedProcessCount` / `m_unattendedMonitor` 成员变量不变，监听逻辑与原 FileDecompression 里的实现**完全等价**。

### 数据流（变化前后对比）

```mermaid
flowchart LR
    subgraph Before[改前]
        A1["InfoWindow\nui.unattended_btn"] --> B1["connectButtonToTool\nnew QProcess"]
        B1 --> C1["无人值守.exe\nstart/finish"]
        C1 --> D1["FileDecompression\n(遗留UI)"]
        D1 --> E1["emit signal\nunattendedProcess\nStarted/Finished"]
        E1 --> F1["InfoWindow::ctor 里\nconnect → 启动停止\nUnattendedMonitor"]
    end

    subgraph After[改后]
        A2["InfoWindow\nui.unattended_btn"] --> B2["connectButtonToTool\nnew QProcess"]
        B2 --> C2["无人值守.exe\nstart/finish"]
        C2 --> G2["InfoWindow::\nattachUnattendedProcessWatch\n(直接监听)"]
        G2 --> H2["m_unattendedProcessCount++/--\nm_unattendedMonitor.start()/stop()"]
    end

    Before -->|"删除 FileDecompression 参与监听"| After;

    classDef old fill:#4b2727,stroke:#e06c75,color:#e5e7eb;
    classDef new fill:#1f3a2b,stroke:#51cf66,color:#e5e7eb;
    class Before old; class After new;
```

### 验证用例
| 输入 | 预期 |
|---|---|
| 从 InfoWindow 点无人值守按钮 | 进程 started → `m_unattendedProcessCount`=1 → `m_unattendedMonitor.start()` |
| 关闭无人值守.exe | finished → count=0 → `m_unattendedMonitor.stop()` |
| 连续开 2 个无人值守.exe | started×2 → count=2，只在第一次 startMonitor；关一个 → count=1，不关；关第二个 → count=0，stop |
| 无人值守.exe 启动失败（FailedToStart） | 走 errorOccurred 分支 → count 归零 → stop + deleteLater |
| FileDecompression 对话框 | 只显示两个按钮（影像解压缩、定时解压缩），功能正常；代码侧无残留对无人值守 signal 的 connect |

### 注意
- Release x64 编译通过（IMAGEPS.exe 2026/12/09 最新）；
- `#include "FileDecompression.h"` 在 InfoWindow 里仍需要（构造函数里 `FileDec = new FileDecompression` + `FileDec->show()`）；
- 若未来 FileDecompression.ui 里的 `unattended_btn / unattended_btnf` 也想从 UI 层删掉，只改 `.ui` 即可，不再有代码引用。

---

## v2.25 无人值守：点击按钮不监听（exe 路径拼错 + 启动失败无日志）（2026-12-10）

### 现象
点击主界面「无人值守」按钮后，`unattended_completed.json` 已出现在 IMAGEPS.exe 同级目录，但无人值守生产始终不启动。

### 定位证据
| 证据 | 结论 |
|---|---|
| `bin/config/unattendedLog` 最新日志为 12-04，当天无任何记录 | `UnattendedMonitor::start()` 当天从未被调用 |
| 期望的 `x64\bin\config\...` 目录未生成 | 同上（`start()` 若执行会创建该目录与默认配置） |
| `x64\Release\Software\无人值守.exe` 不存在，实际文件在 `x64\Release\无人值守.exe` | 按钮拼出的路径无效 |

### 根因
1. `connectButtonToTool` 对所有工具统一拼 `<appDir>/Software/<工具名>`，但 `无人值守.exe`（以及 `定时解压缩.exe`、`影像解压缩工具.exe`）随安装包放在**根目录**，`FileDecompression` 里的实现就是 `<appDir>/<工具名>`；
2. 路径不存在时 `QProcess` 只会异步 `FailedToStart`，原代码该分支不写任何日志（静默失败），监听器自然从未启动，现场无法定位；
3. 监听者/配置/日志路径按**工作目录**相对解析，双击启动（CWD=exe 目录）与调试启动（CWD=工程目录）会落到两个不同位置，日志容易"丢"。

### 修改清单
| 文件 | 内容 |
|---|---|
| `IMAGEPS_InfoWindow.h` | 新增 `resolveToolPath()`、`launchTool()` 声明 |
| `IMAGEPS_InfoWindow.cpp` | 新增 `resolveToolPath()`：算子仍为 `Software/`；`无人值守.exe` 根目录优先、`Software/` 兜底；新增 `launchTool()`：统一启动外部工具并在路径为空时写错误日志；`startToolProcess` / `connectActionToTool` / `connectButtonToTool` 三处改为调用 `launchTool()`，删除重复的拼路径代码 |
| `IMAGEPS_InfoWindow.cpp` | `attachUnattendedProcessWatch()` 增加三条日志：程序已启动（含实际路径）、已退出（含退出码与剩余进程数）、启动失败（含路径与 `errorString`） |
| `UnattendedMonitor.h` | `log()` 从 private 提到 public，供主界面记录启动失败信息 |
| `UnattendedMonitor.cpp` | 配置/日志目录改为按 `applicationDirPath()` 解析 `../bin/config/...`，双击与调试启动写到同一位置 |

### 数据流（修好后）

```mermaid
flowchart TD
    A[主界面点“无人值守”按钮] --> B["launchTool 无人值守.exe"]
    B --> C{"根目录存在?"}
    C -->|是| D["start 根目录 exe"]
    C -->|否| E{"Software 目录存在?"}
    E -->|是| F["start Software 下 exe"]
    E -->|否| G["写 PSERROR 日志<br/>未找到无人值守程序"]
    D --> H[started 信号]
    F --> H
    H --> I["日志: 程序已启动 + 路径<br/>count=1 → monitor.start"]
    I --> J["轮询 json → 建工程 → 全流程"]
    J --> K[任务结束 → 继续待命]
```

### 验证用例
| 输入 | 预期 |
|---|---|
| 点无人值守按钮（exe 在根目录） | 进程启动，日志出现「无人值守程序已启动: ...\无人值守.exe」与「监听已启动」 |
| 根目录与 Software 都没有 exe | 日志出现「未找到无人值守程序，已尝试: A 或 B」，不静默 |
| json 落在 IMAGEPS.exe 同级 | 1~2 秒内被认领到 `pending/`，随后建工程并开始生产 |
| 关闭无人值守.exe | 日志「无人值守程序已退出（退出码 0），仍在运行 0 个」+「监听已停止」 |
| 其它算子（如 PSImageInter.exe） | 仍按 `Software/` 启动，行为不变 |

### 注意
- 监听生命周期仍按 v2.18/v2.24 约定"跟随无人值守.exe 启停"；若从资源管理器双击 exe，IMAGEPS 侧不会监听；
- 无人值守的配置与日志路径现在固定相对 `IMAGEPS.exe` 所在目录，现场排查统一看 `<exe目录>/../bin/config/unattendedLog`。

---

## v2.26 无人值守：监听改为随主程序常驻（2026-12-10）

### 现象
v2.25 修好 exe 路径后，从主界面按钮能正常打开 `无人值守.exe`，但 `unattended_completed.json` 落盘后依然不开始生产。

### 定位证据
| 观察 | 结论 |
|---|---|
| `x64\bin\config\unattendedLog` 目录 16:53:14 被创建，但**没有任何 .log 文件** | 该目录由 `UnattendedMonitor` 构造时 `Logger::setConfig → initLogDir` 创建；只要 `start()` 或任一 `log()` 被调用就必然产生日志文件 |
| `x64\bin\config\systemConfig\unattended.ini` 不存在 | `start()` 执行时会自动创建该默认配置，说明 `start()` 从未被调用 |
| 新 exe 内已含「无人值守程序已启动/未找到无人值守程序」字符串 | 代码已编入，排除编译未更新 |

### 根因
监听启动被绑在 `QProcess::started` 信号链上：按钮点击 → 授权校验 → 拼路径 → 进程启动 → started → `monitor.start()`。任一环未触发（授权校验返回 false、信号未连接、进程信号异常），监听就完全不启动，且只有部分环节写日志，现场表现为"静默不生产"。

### 修改
| 文件 | 内容 |
|---|---|
| `IMAGEPS_InfoWindow.cpp` 构造函数 | 创建 `UnattendedMonitor` 后立即 `m_unattendedMonitor->start()`：主程序启动即轮询，`unattended.ini` 的 `Enabled=false` 时仍跳过监听 |
| `IMAGEPS_InfoWindow.cpp::attachUnattendedProcessWatch` | 只保留 started/finished/FailedToStart 的日志记录，删除 `stop()` 调用，`无人值守.exe` 开关不再影响监听 |

### 数据流

```mermaid
flowchart TD
    A["IMAGEPS 启动"] --> B["monitor.start()<br/>读 unattended.ini"]
    B --> C{"Enabled?"}
    C -->|false| D["不监听（日志说明）"]
    C -->|true| E["每 1s 轮询监听目录"]
    E --> F{"unattended_completed.json 稳定?"}
    F -->|否| E
    F -->|是| G["归档到 pending/ → 解析 → 移入 outputpath"]
    G --> H["jobReady → 建工程 → 全流程"]
    H --> I["结束回待命，继续轮询"]
    J["无人值守.exe 启动/退出"] -.->|仅记录日志| E
```

### 验证用例
| 输入 | 预期 |
|---|---|
| 启动 IMAGEPS | 日志立即出现「无人值守监听已启动，监听目录: <exe目录>」 |
| 不点按钮，直接把 json 放进 exe 同级目录 | 1~2 秒内被认领并开始建工程 |
| 点按钮打开/关闭 无人值守.exe | 只多两条「程序已启动/已退出」日志，监听不中断 |
| `unattended.ini` 设 `Enabled=false` | 启动时不监听，日志提示跳过 |

### 注意
- 与 v2.18 的"跟随无人值守.exe 启停"约定相反：现在只要 IMAGEPS 开着就监听，`enabled=false` 可关闭；
- 若监听目录里留着上次未处理的 `unattended_completed.json`，下次启动会被立即执行（历史行为一致，处理完会移入 `outputpath`）。

---

## v2.27 无人值守：恢复"只在 无人值守.exe 运行时领取任务"（2026-12-10）

### 需求
v2.26 常驻监听可用，但只要 IMAGEPS 开着就监听，不符合"只在无人值守.exe 启动时监听"的现场习惯。

### 方案：进程门控（不用 QProcess 信号）
- `UnattendedMonitor` 保留 `QTimer` 常驻轮询（`start()` 仍由主程序启动时调用），但每次轮询先用**进程快照**判断 `无人值守.exe` 是否在运行：
  - Windows：`CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS)` 遍历进程名，`_wcsicmp` 与 `L"无人值守.exe"` 比较；
  - 非 Windows：直接返回 true（该平台没有此程序，保持常驻）。
- 只有进程在运行时才 `claimCompletedFile()` 领取新 json；**已认领/已排队/正在执行**的任务不受进程退出影响，继续跑完。
- 进程状态切换只在日志里记一次：「检测到无人值守.exe 运行，开始监听任务文件」/「无人值守.exe 未运行，暂停领取新任务」。

### 为什么不用 QProcess 信号
v2.25/v2.26 的故障表明 `QProcess::started → monitor.start()` 这条链脆弱且无日志：从资源管理器启动 exe、按钮链路任一环失效时监听都不会工作。进程快照与"谁启动了 exe"无关，行为确定。

### 数据流

```mermaid
flowchart TD
    A["IMAGEPS 启动 → monitor.start()<br/>（定时器常驻）"] --> B["每 1s: 进程快照查 无人值守.exe"]
    B --> C{"进程在运行?"}
    C -->|否| D["不领取新 json<br/>已排队任务照常执行"]
    C -->|是| E["扫描监听目录"]
    E --> F{"unattended_completed.json 稳定?"}
    F -->|否| B
    F -->|是| G["归档 pending/ → 解析 → 移入 outputpath"]
    G --> H["jobReady → 建工程 → 全流程"]
    H --> I["结束回待命"]
    D --> B
```

### 验证用例
| 输入 | 预期 |
|---|---|
| 只启动 IMAGEPS，不开 无人值守.exe，把 json 放进监听目录 | 日志「未运行，暂停领取新任务」，json 保持原样不动 |
| 再启动 无人值守.exe | 日志「开始监听任务文件」，1~2 秒内认领 json 并开始生产 |
| 任务执行中关闭 无人值守.exe | 当前任务继续跑完；期间落盘的新 json 不被领取，等下次 exe 启动 |
| 从资源管理器双击启动 无人值守.exe | 同样能识别并开始监听（不再依赖 QProcess 信号） |

### 注意
- `unattended.ini` 的 `Enabled=false` 仍是总开关；
- 进程名固定为 `无人值守.exe`，若现场改名需同步改 `UnattendedMonitor.cpp::isUnattendedProcessRunning()`；
- 排查用的临时日志已按现场要求删除：`attachUnattendedProcessWatch` 整体移除（含 `m_unattendedProcessCount`），`IMAGEPS_InfoWindow` 不再向无人值守日志写"程序已启动/已退出/未找到程序"，进程门控的状态切换日志也去掉；只保留原有业务日志（监听已启动/已停止、认领、解析、移动、失败原因）。
