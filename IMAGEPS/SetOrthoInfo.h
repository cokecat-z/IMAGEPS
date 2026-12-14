#ifndef SETORTHOINFO_H
#define SETORTHOINFO_H

#include <QDialog>
#include <QSettings>
#include <QMap>
#include <QString>
#include "ui_SetOrthoInfo.h"
#include "ProjectSetting.h"

class IMAGEPS;

class SetOrthoInfo : public QDialog
{
	Q_OBJECT

public:
	explicit SetOrthoInfo(IMAGEPS* parentImagePS = nullptr, QWidget* parent = nullptr);

	//explicit SetOrthoInfo(QWidget *parent = nullptr);
	~SetOrthoInfo();
	Ui::SetOrthoInfo ui;

	QString m_configFile = "ortho_settings.ini";  // 统一配置文件路径 
	void setconfigFile();

	// 保存所有文件设置到单一配置文件 
	void saveAllSettingsToFile(const QString& configFile);

	// 从单一配置文件加载特定文件的设置 
	void loadSettingsFromFile(const QString& configFile, const QString& fileName);

	// 从单一配置文件加载多个文件的共同设置 
	void loadCommonSettingsFromFile(const QString& configFile, const QStringList& fileNames);

	// 设置当前文件列表 
	void setCurrentFileList(const QStringList& filePaths);

	// 获取当前文件列表 
	QStringList getCurrentFileList() const;

	//获取文件配置信息 
	QMap<QString, QString> getFileConfigInfo(const QString& fileName);

	// 预定义投影坐标系表（由 loadConfig() 从 国家投影信息.txt 加载）
	// 一级键=坐标系类型（"China2000"、"WGS84"、"UTM"），二级键=描述名（带度带/带号/中央经线），值=PredefineData(PROJCS/Datum/...字段)
	QMap<QString, QMap<QString, PredefineData>> tranData;

	// 自动匹配投影坐标系（无人值守/自动化可用，不依赖 SetOrthoInfo UI 上 comboBox 的当前值）
	// coordType: "China2000" | "WGS84"
	// degreeType: "3" | "6"
	// hasZoneNumber: true=有带号(带号在中央经线前4位), false=无带号
	PredefineData findCoordinateSystem(const QString& coordType, const QString& imagePath,
		const QString& degreeType, bool hasZoneNumber);

	// UTM 类型匹配（用影像中心经纬度算 zone 和 N/S 半球，tranData 里查）
	PredefineData findUTMCoordinateSystem(const QString& coordType, const QString& imagePath);

private slots:
	void on_toolButton_clicked();

private:
	IMAGEPS* m_imagePS;
	ProjectSetting  projectSetting;
	QStringList m_filePath;  // 存储文件路径
	QStringList m_currentFileList;

	void initWidget();
	void connects();
	void loadConfig();

	void setPROJCStextSlot(QString PROJCStext);

	// 获取当前控件状态 
	QMap<QString, QVariant> getCurrentSettings() const;

	// 应用设置到UI 
	void applySettingsToUI(const QMap<QString, QVariant>& settings);

	// 老签名：从 SetOrthoInfo UI 取值后转调上面的新重载（保留给 UI 槽函数用）
	PredefineData findCoordinateSystem(const QString& coordType, const QString& imagePath);

};
#endif
