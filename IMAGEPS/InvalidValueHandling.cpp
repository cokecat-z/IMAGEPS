#include "InvalidValueHandling.h"

//InvalidValueHandling* InvalidValueHandling::instance = nullptr;

InvalidValueHandling::InvalidValueHandling(QWidget *parent)
	: QDialog(parent)
{
	ui.setupUi(this);
	setWindowTitle(QString::fromLocal8Bit("无效值处理"));
	setWindowIcon(QIcon(u8":/resource/menu/工具/无效值处理.png"));

	QString exeDir = QCoreApplication::applicationDirPath();
	QDir dir(exeDir);
	this->appDirPath = dir.absolutePath();

	initWidget();
	connects();
}

InvalidValueHandling::~InvalidValueHandling()
{}

void InvalidValueHandling::initWidget()
{
	//setWindowFlags(Qt::Dialog | Qt::MSWindowsFixedSizeDialogHint);
	setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint); // 移除帮助按钮

	buttonGroup_model = {
		ui.Invalidvaluereplacement_btn, ui.ImageZeroValueProcessing_btn , ui.Invalidvaluelookup_btn
	};

	QStringList iconPaths = {
		QString::fromLocal8Bit(":/resource/menu/工具/无效值替换.png"),
		QString::fromLocal8Bit(":/resource/menu/子菜单/影像零值处理.png"),
		/*QString::fromLocal8Bit(":/resource/menu/工具/影像零值处理(白点)并行版.png"),*/
		QString::fromLocal8Bit(":/resource/menu/工具/无效值查找.png")
	};

	// 为每个按钮设置图标
	for (int i = 0; i < buttonGroup_model.size(); ++i) {
		buttonGroup_model[i]->setIcon(QIcon(iconPaths[i]));
		buttonGroup_model[i]->setIconSize(QSize(32, 32));
	}
}

void InvalidValueHandling::connects() {

	m_toolConnections = {
		//无效值替换
		{"PSImageValueRelaceTool.exe", {
			ui.Invalidvaluereplacement_btn,
			ui.Invalidvaluereplacement_btnf
		}},

		////影像零值处理(白点)
		//{"PSWhiteDotEraseTool.exe", {
		//	ui.ImageZeroValueProcessing_btn,
		//	ui.ImageZeroValueProcessing_btnf
		//}},

		//////影像零值处理(白点)并行版
		////{"PSWhiteDotEraseTool2.exe", {
		////	ui.ImageZerovalueProcessings_btn,
		////	ui.ImageZerovalueProcessings_btnf
		////}},

		////无效值查找
		//{"PSHoleCheckTool.exe", {
		//	ui.Invalidvaluelookup_btn,
		//	ui.Invalidvaluelookup_btnf
		//}}
	};

	m_moduleConnections = {
		//无效值查找
		{"HoleCheckTool.exe", {
			ui.Invalidvaluelookup_btn,
			ui.Invalidvaluelookup_btnf
		}},

		//影像零值处理(白点)
		{"PSWhiteDotEraseTool.exe", {
		//{"PSWhiteDotErase.exe", {
			ui.ImageZeroValueProcessing_btn,
			ui.ImageZeroValueProcessing_btnf
		}}
	};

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
							QString::fromLocal8Bit("/Software/") + it.key();
						QProcess* process = new QProcess(this);
						process->start(fullToolPath);
					});
				}
			}
		}
	}

	// 移除空指针 
	for (auto& toolList : m_moduleConnections) {
		toolList.erase(std::remove_if(toolList.begin(), toolList.end(),
			[](QObject* obj) { return obj == nullptr; }), toolList.end());
	}

	for (auto it = m_moduleConnections.begin(); it != m_moduleConnections.end(); ++it) {
		//connectMultipleUIToTool(it.key(), it.value());
		for (QObject* uiElement : it.value()) {
			if (QAction* action = qobject_cast<QAction*>(uiElement)) {
				if (action) {
					connect(action, &QAction::triggered, this, [=]() {
						// === 1. 验证软件授权===
						if (!PublicFunctions::validateSoftwareLicense()) {
							return 0;
						}

						// === 2. 验证硬件狗许可证===
						if (!PublicFunctions::validateDogLicense()) {
							return 0;
						}
						QString fullToolPath = this->appDirPath +
							"/" + it.key();
						QProcess* process = new QProcess(this);
						process->start(fullToolPath);
					});
				}
			}
			else if (QPushButton* button = qobject_cast<QPushButton*>(uiElement)) {
				if (button) {
					connect(button, &QPushButton::clicked, this, [=]() {
						// === 1. 验证软件授权===
						if (!PublicFunctions::validateSoftwareLicense()) {
							return 0;
						}

						// === 2. 验证硬件狗许可证===
						if (!PublicFunctions::validateDogLicense()) {
							return 0;
						}
						QString fullToolPath = this->appDirPath +
							"/" + it.key();
						QProcess* process = new QProcess(this);
						process->start(fullToolPath);
					});
				}
			}
		}
	}
}