#include "FileDecompression.h"


FileDecompression::FileDecompression(QWidget *parent)
	: QDialog(parent)
{
	ui.setupUi(this);
	setWindowTitle(QString::fromLocal8Bit("文件解压缩"));
	setWindowIcon(QIcon(u8":/resource/menu/工具/遥感影像解压缩.png"));

	QString exeDir = QCoreApplication::applicationDirPath();
	QDir dir(exeDir);
	this->appDirPath = dir.absolutePath();

	initWidget();
	connects();
}

FileDecompression::~FileDecompression()
{}

void FileDecompression::initWidget()
{
	//setWindowFlags(Qt::Dialog | Qt::MSWindowsFixedSizeDialogHint);
	setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint); // 移除帮助按钮

	buttonGroup_model = {
		ui.FileDecompressionTool_btn, ui.DataScheduledDecompression_btn
	};

	QStringList iconPaths = {
		QString::fromLocal8Bit(":/resource/menu/工具/DEM镶嵌.png"),
		QString::fromLocal8Bit(":/resource/menu/工具/遥感影像解压缩.png"),
		QString::fromLocal8Bit(":/resource/menu/yxzq-icon.png")
	};

	// 为每个按钮设置图标
	for (int i = 0; i < buttonGroup_model.size(); ++i) {
		buttonGroup_model[i]->setIcon(QIcon(iconPaths[i]));
		buttonGroup_model[i]->setIconSize(QSize(32, 32));
	}

	ui.unattended_btnf->setVisible(false);
	ui.unattended_btn->setVisible(false);
}

void FileDecompression::connects() {

	m_toolConnections = {
		//单机处理
		{u8"影像解压缩工具.exe", {
			ui.FileDecompressionTool_btn,
			ui.FileDecompressionTool_btnf
		}},
		//定时处理
		{u8"定时解压缩.exe", {
			ui.DataScheduledDecompression_btn,
			ui.DataScheduledDecompression_btnf
		}}
	};

	//m_moduleConnections = {
	//	//定时处理
	//	{"DataScheduledDecompression.exe", {
	//		ui.DataScheduledDecompression_btn,
	//		ui.DataScheduledDecompression_btnf
	//	}}
	//};

	// 移除空指针 
	for (auto& toolList : m_toolConnections) {
		toolList.erase(std::remove_if(toolList.begin(), toolList.end(),
			[](QObject* obj) { return obj == nullptr; }), toolList.end());
	}

	for (auto it = m_toolConnections.begin(); it != m_toolConnections.end(); ++it) {

		for (QObject* uiElement : it.value()) {
			if (QPushButton* button = qobject_cast<QPushButton*>(uiElement)) {
				if (button) {
					connect(button, &QPushButton::clicked, this, [=]() {
						QString fullToolPath = this->appDirPath +
							QString::fromLocal8Bit("/") + it.key();
						QProcess* process = new QProcess(this);
						process->start(fullToolPath);
					});
				}
			}
		}
	}

	//// 移除空指针 
	//for (auto& toolList : m_moduleConnections) {
	//	toolList.erase(std::remove_if(toolList.begin(), toolList.end(),
	//		[](QObject* obj) { return obj == nullptr; }), toolList.end());
	//}

	//for (auto it = m_moduleConnections.begin(); it != m_moduleConnections.end(); ++it) {
	//	//connectMultipleUIToTool(it.key(), it.value());
	//	for (QObject* uiElement : it.value()) {
	//		if (QAction* action = qobject_cast<QAction*>(uiElement)) {
	//			if (action) {
	//				connect(action, &QAction::triggered, this, [=]() {
	//					// === 1. 验证软件授权===
	//					if (!PublicFunctions::validateSoftwareLicense()) {
	//						return 0;
	//					}

	//					// === 2. 验证硬件狗许可证===
	//					if (!PublicFunctions::validateDogLicense()) {
	//						return 0;
	//					}
	//					QString fullToolPath = this->appDirPath +
	//						"/FileDecompression/timer/" + it.key();
	//					QProcess* process = new QProcess(this);
	//					process->start(fullToolPath);
	//				});
	//			}
	//		}
	//		else if (QPushButton* button = qobject_cast<QPushButton*>(uiElement)) {
	//			if (button) {
	//				connect(button, &QPushButton::clicked, this, [=]() {
	//					// === 1. 验证软件授权===
	//					if (!PublicFunctions::validateSoftwareLicense()) {
	//						return 0;
	//					}

	//					// === 2. 验证硬件狗许可证===
	//					if (!PublicFunctions::validateDogLicense()) {
	//						return 0;
	//					}
	//					QString fullToolPath = this->appDirPath +
	//						"/FileDecompression/timer/" + it.key();
	//					QProcess* process = new QProcess(this);
	//					process->start(fullToolPath);
	//				});
	//			}
	//		}
	//	}
	//}
}