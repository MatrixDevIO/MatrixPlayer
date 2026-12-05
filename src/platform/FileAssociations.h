#pragma once

#include <QString>
#include <QStringList>

// Windows 文件类型关联（写入 HKEY_CURRENT_USER\Software\Classes，无需管理员权限）。
// 其他平台不支持，所有接口返回空 / false。
namespace FileAssociations {

// 支持关联的常见视频扩展名（不含点号）。
QStringList videoExtensions();

bool isSupported();

// 全部视频格式当前是否都指向 MatrixPlayer。
bool isAssociated();

// 注册 / 取消注册全部视频格式；失败时通过 error 返回原因。
bool associateAll(QString* error = nullptr);
bool disassociateAll(QString* error = nullptr);

QString progId();

} // namespace FileAssociations
