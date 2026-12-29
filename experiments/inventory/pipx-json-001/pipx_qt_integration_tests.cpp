#include "core_model.hpp"
#include "pipx_adapter.hpp"
#include "qt_software_list_model.hpp"

#include <QString>
#include <QVariant>

#include <iostream>
#include <string>
#include <vector>

using namespace ecosystem::core;
using namespace ecosystem::inventory::pipx;

namespace {
int checks = 0;

void check(bool condition, const char *label)
{
    ++checks;
    if (!condition) {
        std::cerr << "FAIL: " << label << '\n';
        std::exit(1);
    }
}
} // namespace

int main()
{
    const std::string json = R"({
  "pipx_spec_version": "0.1",
  "venvs": {
    "black": {
      "metadata": {
        "pipx_metadata_version": "0.12",
        "environment": "black",
        "main_package": {
          "package": "black",
          "package_version": "24.10.0"
        }
      }
    },
    "black-tools": {
      "metadata": {
        "pipx_metadata_version": "0.12",
        "environment": null,
        "main_package": {
          "package": "black",
          "package_version": "24.10.0"
        }
      }
    }
  }
})";

    const std::string pipx_home = "/tmp/pipxhome";

    PipxAdapter adapter(json, pipx_home);

    SnapshotInputs inputs;
    inputs.source_id = "pipx";
    inputs.capture_id = "pipx-qt-capture";
    inputs.generation = 1;
    inputs.state = SnapshotState::complete;

    const auto installed_snapshot = adapter.discover_instances(inputs);
    const auto candidate_snapshot = adapter.discover_candidates(inputs);

    check(installed_snapshot.instances.size() == 2,
          "pipx snapshot exposes both synthetic venv instances");
    check(installed_snapshot.instances[0].software_id.value ==
              installed_snapshot.instances[1].software_id.value,
          "both instances share the same canonical package name");
    check(installed_snapshot.instances[0].instance_id.value !=
              installed_snapshot.instances[1].instance_id.value,
          "distinct venv keys produce distinct stable instance ids");
    check(installed_snapshot.instances[0].version.descriptor.raw == "24.10.0",
          "first instance preserves installed version");
    check(installed_snapshot.instances[1].version.descriptor.raw == "24.10.0",
          "second instance preserves installed version");
    check(candidate_snapshot.candidates.empty(),
          "candidate snapshot stays empty");

    const auto core_snapshot =
        reconcile_snapshots(installed_snapshot, candidate_snapshot);

    check(core_snapshot.records.size() == 2,
          "Core reconciliation preserves both pipx instances");
    for (const auto &record : core_snapshot.records) {
        check(record.update_status == UpdateStatus::unknown,
              "no candidate keeps updateStatus unknown");
        check(!record.candidate.has_value(),
              "no candidate is attached to either instance");
        check(record.installed.version.descriptor.raw == "24.10.0",
              "Core preserves installed versions without a candidate");
        check(record.installed.software_id.value == "black",
              "Core preserves the shared software id");
    }

    const auto rows = to_software_row_dtos(core_snapshot);
    check(rows.size() == 2, "DTO projection keeps both rows");
    check(rows[0].software_id == rows[1].software_id,
          "DTO projection preserves the same software id");
    check(rows[0].instance_id != rows[1].instance_id,
          "DTO projection preserves distinct instance ids");
    for (const auto &row : rows) {
        check(row.candidate_version.empty(),
              "candidateVersion is empty when no candidate exists");
        check(row.update_status == UpdateStatus::unknown,
              "DTO updateStatus stays unknown without a candidate");
        check(row.installed_version == "24.10.0",
              "DTO preserves installed version");
    }

    const std::string instance_id_0 =
        installed_snapshot.instances[0].instance_id.value;
    const std::string instance_id_1 =
        installed_snapshot.instances[1].instance_id.value;

    QtSoftwareListModel model;
    model.setRows(rows);

    check(model.rowCount() == 2, "Qt model exposes both synthetic rows");

    const auto roles = model.roleNames();
    check(roles.size() == 8, "Qt model exposes exactly eight stable roles");
    check(roles.value(QtSoftwareListModel::SoftwareIdRole) == "softwareId",
          "softwareId role name is stable");
    check(roles.value(QtSoftwareListModel::InstanceIdRole) == "instanceId",
          "instanceId role name is stable");
    check(roles.value(QtSoftwareListModel::InstalledVersionRole) == "installedVersion",
          "installedVersion role name is stable");
    check(roles.value(QtSoftwareListModel::CandidateVersionRole) == "candidateVersion",
          "candidateVersion role name is stable");
    check(roles.value(QtSoftwareListModel::UpdateStatusRole) == "updateStatus",
          "updateStatus role name is stable");
    check(roles.value(QtSoftwareListModel::VersionRelationRole) == "versionRelation",
          "versionRelation role name is stable");
    check(roles.value(QtSoftwareListModel::CandidateTrustRole) == "candidateTrust",
          "candidateTrust role name is stable");
    check(roles.value(QtSoftwareListModel::CandidateRiskRole) == "candidateRisk",
          "candidateRisk role name is stable");

    const QModelIndex first_index = model.index(0, 0);
    check(first_index.isValid(), "first Qt row index is valid");
    check(model.data(first_index, QtSoftwareListModel::SoftwareIdRole).toString() ==
              "black",
          "Qt softwareId matches the synthetic package name");
    check(model.data(first_index, QtSoftwareListModel::CandidateVersionRole)
              .toString()
              .isEmpty(),
          "Qt candidateVersion is empty without a candidate");
    check(model.data(first_index, QtSoftwareListModel::UpdateStatusRole).toString() ==
              "unknown",
          "Qt updateStatus is unknown without a candidate");

    const QString qt_instance_id_0 =
        model.data(model.index(0, 0), QtSoftwareListModel::InstanceIdRole).toString();
    const QString qt_instance_id_1 =
        model.data(model.index(1, 0), QtSoftwareListModel::InstanceIdRole).toString();
    check(qt_instance_id_0 != qt_instance_id_1,
          "Qt model exposes both distinct instance ids");
    check((qt_instance_id_0.toStdString() == instance_id_0 &&
           qt_instance_id_1.toStdString() == instance_id_1) ||
              (qt_instance_id_0.toStdString() == instance_id_1 &&
               qt_instance_id_1.toStdString() == instance_id_0),
          "Qt instance ids match the synthetic pipx identities");
    check(model.data(model.index(0, 0), QtSoftwareListModel::InstalledVersionRole)
              .toString() == "24.10.0",
          "Qt installedVersion is exposed for the first row");
    check(model.data(model.index(1, 0), QtSoftwareListModel::InstalledVersionRole)
              .toString() == "24.10.0",
          "Qt installedVersion is exposed for the second row");

    std::cout << "OK " << checks << " checks\n";
    return 0;
}
