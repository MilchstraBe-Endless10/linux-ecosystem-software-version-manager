#pragma once

#include <QString>

namespace ecosystem::inventory::pacman {

bool trusted_root_directory(const QString &path);
bool trusted_root_regular_file(const QString &path, bool executable);
bool trusted_root_symlink_to_file(const QString &path, const QString &target,
                                  bool executable);

} // namespace ecosystem::inventory::pacman
