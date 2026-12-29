#include "core_model.hpp"
#include "npm_adapter.hpp"
#include "qt_software_list_model.hpp"

#include <QString>
#include <QVariant>

#include <iostream>
#include <string>
#include <vector>

using namespace ecosystem::core;
using namespace ecosystem::inventory::npm_global;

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
    const std::string json = R"({"dependencies": {"lodash": {"version": "4.17.21"}}})";

    const std::string prefix_a = "/usr/lib/node_modules";
    const std::string prefix_b = "/home/me/.npm-global/lib/node_modules";

    NpmGlobalAdapter adapter_a(json, prefix_a);
    NpmGlobalAdapter adapter_b(json, prefix_b);

    SnapshotInputs inputs;
    inputs.source_id = "npm-global";
    inputs.capture_id = "npm-qt-capture";
    inputs.generation = 1;
    inputs.state = SnapshotState::complete;

    const auto snap_a = adapter_a.discover_instances(inputs);
    const auto snap_b = adapter_b.discover_instances(inputs);
    const auto candidate_snapshot = adapter_a.discover_candidates(inputs);

    check(snap_a.instances.size() == 1, "prefix A exposes one npm instance");
    check(snap_b.instances.size() == 1, "prefix B exposes one npm instance");
    check(snap_a.instances[0].software_id.value ==
              snap_b.instances[0].software_id.value,
          "both instances share the same package name");
    check(snap_a.instances[0].instance_id.value !=
              snap_b.instances[0].instance_id.value,
          "distinct global prefixes produce distinct stable instance ids");
    check(snap_a.instances[0].version.descriptor.raw == "4.17.21",
          "prefix A preserves installed version");
    check(snap_b.instances[0].version.descriptor.raw == "4.17.21",
          "prefix B preserves installed version");

    // Combine the two same-name instances into one installed snapshot.
    auto installed_snapshot = snap_a;
    for (const auto &instance : snap_b.instances) {
        installed_snapshot.instances.push_back(instance);
    }

    const auto core_snapshot =
        reconcile_snapshots(installed_snapshot, candidate_snapshot);

    check(core_snapshot.records.size() == 2,
          "Core snapshot retains both npm instances");
    for (const auto &record : core_snapshot.records) {
        check(record.update_status == UpdateStatus::unknown,
              "no candidate keeps updateStatus unknown");
        check(!record.candidate.has_value(),
              "no candidate is attached to either instance");
        check(record.installed.version.descriptor.raw == "4.17.21",
              "Core preserves installed versions without a candidate");
    }

    const auto rows = to_software_row_dtos(core_snapshot);
    check(rows.size() == 2, "DTO projection keeps both rows");
    for (const auto &row : rows) {
        check(row.candidate_version.empty(),
              "candidateVersion is empty when no candidate exists");
        check(row.update_status == UpdateStatus::unknown,
              "DTO updateStatus stays unknown without a candidate");
        check(row.installed_version == "4.17.21",
              "DTO preserves installed version");
    }

    const std::string instance_id_a =
        snap_a.instances[0].instance_id.value;
    const std::string instance_id_b =
        snap_b.instances[0].instance_id.value;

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
              "lodash",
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
    check((qt_instance_id_0.toStdString() == instance_id_a &&
           qt_instance_id_1.toStdString() == instance_id_b) ||
              (qt_instance_id_0.toStdString() == instance_id_b &&
               qt_instance_id_1.toStdString() == instance_id_a),
          "Qt instance ids match the synthetic npm identities");
    check(model.data(model.index(0, 0), QtSoftwareListModel::InstalledVersionRole)
              .toString() == "4.17.21",
          "Qt installedVersion is exposed for the first row");
    check(model.data(model.index(1, 0), QtSoftwareListModel::InstalledVersionRole)
              .toString() == "4.17.21",
          "Qt installedVersion is exposed for the second row");

    std::cout << "OK " << checks << " checks\n";
    return 0;
}