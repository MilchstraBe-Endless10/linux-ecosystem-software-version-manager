#include "core_model.hpp"
#include "flatpak_adapter.hpp"
#include "qt_software_list_model.hpp"

#include <QString>
#include <QVariant>

#include <iostream>
#include <string>
#include <vector>

using namespace ecosystem::core;
using namespace ecosystem::inventory::flatpak_readonly;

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
    FlatpakFixture fixture;

    FlatpakInstalledRef user_ref;
    user_ref.app_id = "org.example.Editor";
    user_ref.scope = "user";
    user_ref.install_root = "/var/lib/flatpak/user";
    user_ref.architecture = "x86_64";
    user_ref.branch = "stable";
    user_ref.origin = "flathub";
    user_ref.version = "1.0.0";

    FlatpakInstalledRef system_ref = user_ref;
    system_ref.scope = "system";
    system_ref.install_root = "/var/lib/flatpak/system";
    system_ref.version = "1.0.0";

    fixture.installed_refs = {user_ref, system_ref};
    fixture.icons.push_back({"org.example.Editor", "org.example.Editor-symbolic"});

    FlatpakMockAdapter adapter(fixture);

    SnapshotInputs inputs;
    inputs.source_id = "flatpak-mock";
    inputs.capture_id = "flatpak-qt-capture";
    inputs.generation = 1;
    inputs.state = SnapshotState::complete;

    const auto installed_snapshot = adapter.discover_instances(inputs);
    const auto candidate_snapshot = adapter.discover_candidates(inputs);

    check(installed_snapshot.instances.size() == 2,
          "Flatpak mock exposes both synthetic installed refs");
    check(installed_snapshot.instances[0].software_id.value ==
              installed_snapshot.instances[1].software_id.value,
          "both refs share the same app id");
    check(installed_snapshot.instances[0].instance_id.value !=
              installed_snapshot.instances[1].instance_id.value,
          "user and system installation identities produce distinct instance ids");

    const auto core_snapshot =
        reconcile_snapshots(installed_snapshot, candidate_snapshot);

    check(core_snapshot.records.size() == 2,
          "Core snapshot retains both Flatpak instances");
    for (const auto &record : core_snapshot.records) {
        check(record.update_status == UpdateStatus::unknown,
              "no candidate keeps updateStatus unknown");
        check(!record.candidate.has_value(),
              "no candidate is attached to either instance");
    }

    const auto rows = to_software_row_dtos(core_snapshot);
    check(rows.size() == 2, "DTO projection keeps both rows");
    for (const auto &row : rows) {
        check(row.candidate_version.empty(),
              "candidateVersion is empty when no candidate exists");
        check(row.update_status == UpdateStatus::unknown,
              "DTO updateStatus stays unknown without a candidate");
    }

    const std::string user_instance_id =
        installed_snapshot.instances[0].instance_id.value;
    const std::string system_instance_id =
        installed_snapshot.instances[1].instance_id.value;

    QtSoftwareListModel model;
    model.setRows(rows);

    check(model.rowCount() == 2, "Qt model exposes both synthetic rows");

    const auto roles = model.roleNames();
    check(roles.size() == 9, "Qt model exposes exactly nine stable roles");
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
    check(roles.value(QtSoftwareListModel::IconNameRole) == "iconName",
          "iconName role name is stable");

    const QModelIndex first_index = model.index(0, 0);
    check(first_index.isValid(), "first Qt row index is valid");
    check(model.data(first_index, QtSoftwareListModel::SoftwareIdRole).toString() ==
              "org.example.Editor",
          "Qt softwareId matches the synthetic app id");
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
    check((qt_instance_id_0.toStdString() == user_instance_id &&
           qt_instance_id_1.toStdString() == system_instance_id) ||
              (qt_instance_id_0.toStdString() == system_instance_id &&
               qt_instance_id_1.toStdString() == user_instance_id),
          "Qt instance ids match the synthetic Flatpak identities");
    check(model.data(model.index(0, 0), QtSoftwareListModel::InstalledVersionRole)
              .toString() == "1.0.0",
          "Qt installedVersion is exposed for the first row");
    check(model.data(model.index(1, 0), QtSoftwareListModel::InstalledVersionRole)
              .toString() == "1.0.0",
          "Qt installedVersion is exposed for the second row");
    check(model.data(model.index(0, 0), QtSoftwareListModel::IconNameRole).toString() ==
              "org.example.Editor-symbolic",
          "Qt iconName carries exact Flatpak icon for matched app id");

    // End-to-end negative case: an installed instance with no exact icon association.
    {
        FlatpakFixture missing_fixture;
        FlatpakInstalledRef missing_ref = user_ref;
        missing_ref.app_id = "org.example.NoIcon";
        missing_ref.scope = "user";
        missing_ref.install_root = "/var/lib/flatpak/user";
        missing_ref.version = "2.0.0";
        missing_fixture.installed_refs = {missing_ref};

        FlatpakMockAdapter missing_adapter(missing_fixture);

        SnapshotInputs missing_inputs = inputs;
        missing_inputs.capture_id = "flatpak-qt-missing-capture";

        const auto missing_installed = missing_adapter.discover_instances(missing_inputs);
        const auto missing_candidates = missing_adapter.discover_candidates(missing_inputs);

        check(missing_installed.instances.size() == 1,
              "missing-icon fixture exposes one installed ref");
        check(missing_installed.instances[0].software_id.value == "org.example.NoIcon",
              "missing-icon row keeps its app id");
        check(!missing_adapter.icon_for("org.example.NoIcon").has_value(),
              "no exact icon association for unrelated/missing app id");

        const auto missing_core = reconcile_snapshots(missing_installed, missing_candidates);
        check(missing_core.records.size() == 1,
              "Core keeps the missing-icon instance");
        check(missing_core.records[0].update_status == UpdateStatus::unknown,
              "missing-icon instance keeps unknown update status without a candidate");

        const auto missing_rows = to_software_row_dtos(missing_core);
        check(missing_rows.size() == 1, "DTO projection keeps the missing-icon row");
        check(missing_rows[0].software_id == "org.example.NoIcon",
              "missing-icon DTO keeps software id");
        check(missing_rows[0].icon_name.empty(),
              "DTO iconName is empty without an exact icon association");

        QtSoftwareListModel missing_model;
        missing_model.setRows(missing_rows);
        check(missing_model.rowCount() == 1, "Qt model exposes the missing-icon row");
        const QModelIndex missing_index = missing_model.index(0, 0);
        check(missing_index.isValid(), "missing-icon Qt row index is valid");
        check(missing_model.data(missing_index, QtSoftwareListModel::SoftwareIdRole).toString() ==
                  "org.example.NoIcon",
              "Qt softwareId matches the missing-icon app id");
        check(missing_model.data(missing_index, QtSoftwareListModel::IconNameRole).toString().isEmpty(),
              "Qt iconName is empty for an instance with no exact icon association");
        check(missing_model.data(missing_index, QtSoftwareListModel::UpdateStatusRole).toString() ==
                  "unknown",
              "Qt updateStatus stays unknown for the missing-icon row");
    }

    std::cout << "OK " << checks << " checks\n";
    return 0;
}
