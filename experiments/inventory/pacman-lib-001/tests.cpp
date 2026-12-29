#include "pacman_adapter.hpp"

#include "core_model.hpp"
#include "qt_software_list_model.hpp"

#include <QString>
#include <QVariant>

#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <random>
#include <string>

using namespace ecosystem::inventory::pacman_lib;
using namespace ecosystem::core;

static void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
        throw std::runtime_error(message);
    }
}

static void test_mapping_success()
{
    PacmanPackageRecord rec{"bash", "5.2.21-1", "x86_64"};
    const auto mapped = map_pacman_package(rec);

    check(mapped.error == std::nullopt, "valid package should not produce an error");
    check(mapped.instance.has_value(), "valid package should produce an instance");
    check(mapped.instance->software_id.value == "bash", "software id should be package name");
    check(mapped.instance->version.descriptor.manager == "pacman", "version manager should be pacman");
    check(mapped.instance->version.descriptor.raw == "5.2.21-1", "version should be preserved");
    check(mapped.instance->trust_source == TrustSource::local, "provenance should be local");
    check(mapped.instance->risk == UpdateRisk::unknown, "no update risk should be inferred");
    std::cout << "PASS test_mapping_success\n";
}

static void test_mapping_invalid()
{
    PacmanPackageRecord rec{"", "1.0", "x86_64"};
    const auto mapped = map_pacman_package(rec);

    check(!mapped.instance.has_value(), "invalid metadata should not produce an instance");
    check(mapped.error.has_value(), "invalid metadata should produce an error");
    check(mapped.error->code == SourceErrorCode::invalid_identity,
          "invalid metadata should use invalid_identity");
    check(mapped.error->retryable == false, "metadata error should not be retryable");
    std::cout << "PASS test_mapping_invalid\n";
}

static void test_architecture_identity()
{
    const auto first = map_pacman_package(PacmanPackageRecord{"same", "1.0", "x86_64"});
    const auto second = map_pacman_package(PacmanPackageRecord{"same", "1.0", "aarch64"});

    check(first.instance.has_value() && second.instance.has_value(),
          "both architecture variants should map");
    check(first.instance->instance_id.value != second.instance->instance_id.value,
          "same name with distinct architecture must not alias");
    std::cout << "PASS test_architecture_identity\n";
}

static void test_no_update_candidates()
{
    const auto mapped = map_pacman_package(PacmanPackageRecord{"curl", "8.4.0", "x86_64"});

    check(mapped.instance.has_value(), "valid package should produce an instance");
    check(mapped.instance->risk == UpdateRisk::unknown,
          "mapping must not infer update candidates or risk");
    check(mapped.instance->trust_source == TrustSource::local,
          "mapping should use source-local provenance");
    std::cout << "PASS test_no_update_candidates\n";
}

static void test_empty_candidate_discovery()
{
    PacmanLibAdapter adapter("/nonexistent-root", "/nonexistent-db");
    SnapshotInputs inputs;
    inputs.source_id = "pacman-lib";
    inputs.capture_id = "c1";
    inputs.generation = 1;

    const auto snap = adapter.discover_candidates(inputs);

    check(snap.source_id == "pacman-lib", "candidate snapshot source id should match adapter");
    check(snap.state == SnapshotState::complete, "candidate discovery should be complete");
    check(snap.candidates.empty(), "candidate discovery should return no candidates");
    check(snap.instances.empty(), "candidate discovery should not return installed instances");
    check(snap.errors.empty(), "candidate discovery should not report errors");
    std::cout << "PASS test_empty_candidate_discovery\n";
}

struct TempFixture {
    std::filesystem::path root;
    std::filesystem::path dbpath;

    TempFixture()
    {
        const auto base = std::filesystem::temp_directory_path();
        bool created = false;
        std::filesystem::path candidate;

        for (int attempt = 0; attempt < 100 && !created; ++attempt) {
            candidate = base / ("pacman-lib-001-fixture-" +
                                std::to_string(std::random_device{}()));
            std::error_code ec;
            created = std::filesystem::create_directory(candidate, ec);
        }

        if (!created) {
            throw std::runtime_error("could not create unique temporary fixture directory");
        }

        root = candidate;
        dbpath = root / "var" / "lib" / "pacman";

        try {
            const auto package_dir = dbpath / "local" / "bash-5.2.21-1";
            std::filesystem::create_directories(package_dir);

            {
                std::ofstream version_file(dbpath / "local" / "ALPM_DB_VERSION");
                if (!version_file) {
                    throw std::runtime_error("could not create fixture DB version");
                }
                version_file << "9\n";
            }

            {
                std::ofstream desc_file(package_dir / "desc");
                if (!desc_file) {
                    throw std::runtime_error("could not create fixture package desc");
                }
                desc_file << "%NAME%\n"
                             "bash\n"
                             "%VERSION%\n"
                             "5.2.21-1\n"
                             "%ARCH%\n"
                             "x86_64\n";
            }
        } catch (...) {
            std::error_code ec;
            std::filesystem::remove_all(root, ec);
            throw;
        }
    }

    ~TempFixture()
    {
        std::error_code ec;
        std::filesystem::remove_all(root, ec);
    }
};

static void test_fixture_enumeration()
{
    TempFixture fixture;
    const auto db_lock = fixture.dbpath / "db.lck";
    const auto local_lock = fixture.dbpath / "local" / "db.lck";

    check(!std::filesystem::exists(db_lock), "db.lck must not exist before read path");
    check(!std::filesystem::exists(local_lock), "local db.lck must not exist before read path");

    PacmanLibAdapter adapter(fixture.root.string(), fixture.dbpath.string());
    SnapshotInputs inputs;
    inputs.source_id = "pacman-lib";
    inputs.capture_id = "fixture-c1";
    inputs.generation = 1;

    const auto snap = adapter.discover_instances(inputs);

    check(snap.state == SnapshotState::complete, "fixture enumeration should be complete");
    check(snap.errors.empty(), "fixture enumeration should not report errors");
    check(snap.instances.size() == 1, "fixture enumeration should return one instance");
    check(snap.instances[0].software_id.value == "bash",
          "fixture package name should map");
    check(snap.instances[0].version.descriptor.raw == "5.2.21-1",
          "fixture package version should map");

    const auto expected = map_pacman_package(PacmanPackageRecord{"bash", "5.2.21-1", "x86_64"});
    check(expected.instance.has_value(), "equivalent synthetic record should map");
    check(snap.instances[0].instance_id.value == expected.instance->instance_id.value,
          "fixture identity should include package name and architecture");

    check(!std::filesystem::exists(db_lock), "db.lck must not exist after read path");
    check(!std::filesystem::exists(local_lock), "local db.lck must not exist after read path");
    std::cout << "PASS test_fixture_enumeration\n";
}

static void test_fixture_reconciliation_projection()
{
    TempFixture fixture;
    const auto db_lock = fixture.dbpath / "db.lck";
    const auto local_lock = fixture.dbpath / "local" / "db.lck";

    check(!std::filesystem::exists(db_lock), "db.lck must not exist before read path");
    check(!std::filesystem::exists(local_lock), "local db.lck must not exist before read path");

    PacmanLibAdapter adapter(fixture.root.string(), fixture.dbpath.string());
    SnapshotInputs installed_inputs;
    installed_inputs.source_id = "pacman-lib";
    installed_inputs.capture_id = "fixture-reconcile";
    installed_inputs.generation = 2;

    const auto installed = adapter.discover_instances(installed_inputs);
    check(installed.state == SnapshotState::complete, "fixture enumeration should be complete");
    check(installed.errors.empty(), "fixture enumeration should not report errors");
    check(installed.instances.size() == 1, "fixture enumeration should return one instance");

    SnapshotInputs candidate_inputs = installed_inputs;
    const auto candidates = adapter.discover_candidates(candidate_inputs);
    check(candidates.state == SnapshotState::complete, "candidate discovery should be complete");
    check(candidates.candidates.empty(), "candidate discovery should return no candidates");

    const auto core = reconcile_snapshots(installed, candidates);
    check(core.state == SnapshotState::complete, "reconciled snapshot should be complete");
    check(core.errors.empty(), "reconciled snapshot should not report errors");
    check(core.records.size() == 1, "reconciled snapshot should retain one record");
    check(core.records[0].installed.software_id.value == "bash",
          "reconciled record should retain package name");
    check(core.records[0].installed.instance_id.value == installed.instances[0].instance_id.value,
          "reconciled record should retain instance ID");
    check(core.records[0].installed.version.descriptor.raw == "5.2.21-1",
          "reconciled record should retain installed version");
    check(!core.records[0].candidate.has_value(), "no trusted candidate should be attached");
    check(core.records[0].update_status == UpdateStatus::unknown,
          "update status should remain unknown without candidates");
    check(core.records[0].version_relation == VersionRelation::unknown,
          "version relation should remain unknown without candidates");

    const auto dtos = to_software_row_dtos(core);
    check(dtos.size() == 1, "DTO projection should return one row");
    check(dtos[0].software_id == "bash", "DTO should project software ID");
    check(dtos[0].instance_id == installed.instances[0].instance_id.value,
          "DTO should project instance ID");
    check(dtos[0].installed_version == "5.2.21-1", "DTO should project installed version");
    check(dtos[0].candidate_version.empty(), "DTO should have no candidate version");
    check(dtos[0].update_status == UpdateStatus::unknown, "DTO should project unknown update status");

    check(!std::filesystem::exists(db_lock), "db.lck must not exist after read path");
    check(!std::filesystem::exists(local_lock), "local db.lck must not exist after read path");
    std::cout << "PASS test_fixture_reconciliation_projection\n";
}

static void test_fixture_qt_integration()
{
    TempFixture fixture;
    const auto db_lock = fixture.dbpath / "db.lck";
    const auto local_lock = fixture.dbpath / "local" / "db.lck";

    check(!std::filesystem::exists(db_lock), "db.lck must not exist before read path");
    check(!std::filesystem::exists(local_lock), "local db.lck must not exist before read path");

    PacmanLibAdapter adapter(fixture.root.string(), fixture.dbpath.string());
    SnapshotInputs installed_inputs;
    installed_inputs.source_id = "pacman-lib";
    installed_inputs.capture_id = "fixture-qt";
    installed_inputs.generation = 3;

    const auto installed = adapter.discover_instances(installed_inputs);
    check(installed.state == SnapshotState::complete, "fixture enumeration should be complete");
    check(installed.errors.empty(), "fixture enumeration should not report errors");
    check(installed.instances.size() == 1, "fixture enumeration should return one instance");

    const auto expected = map_pacman_package(PacmanPackageRecord{"bash", "5.2.21-1", "x86_64"});
    check(expected.instance.has_value(), "equivalent synthetic record should map");
    check(installed.instances[0].software_id.value == "bash",
          "installed software ID should be package name");
    check(installed.instances[0].instance_id.value == expected.instance->instance_id.value,
          "stable instance ID should match synthetic identity");
    check(installed.instances[0].version.descriptor.raw == "5.2.21-1",
          "installed version should be preserved as opaque text");
    check(installed.instances[0].version.descriptor.scheme == version_id_001::VersionScheme::opaque,
          "installed version should remain opaque");
    check(installed.instances[0].icon_name.empty(),
          "pacman does not provide icon metadata");

    SnapshotInputs candidate_inputs = installed_inputs;
    const auto candidates = adapter.discover_candidates(candidate_inputs);
    check(candidates.state == SnapshotState::complete, "candidate discovery should be complete");
    check(candidates.candidates.empty(), "candidate discovery should return no candidates");

    const auto core = reconcile_snapshots(installed, candidates);
    check(core.state == SnapshotState::complete, "reconciled snapshot should be complete");
    check(core.errors.empty(), "reconciled snapshot should not report errors");
    check(core.records.size() == 1, "reconciled snapshot should retain one record");
    check(core.records[0].installed.software_id.value == "bash",
          "reconciled record should retain software ID");
    check(core.records[0].installed.instance_id.value == installed.instances[0].instance_id.value,
          "reconciled record should retain instance ID");
    check(core.records[0].installed.version.descriptor.raw == "5.2.21-1",
          "reconciled record should retain installed version");
    check(!core.records[0].candidate.has_value(), "no trusted candidate should be attached");
    check(core.records[0].update_status == UpdateStatus::unknown,
          "update status should remain unknown without candidates");
    check(core.records[0].installed.icon_name.empty(),
          "reconciled icon metadata should remain empty as supported");

    const auto dtos = to_software_row_dtos(core);
    check(dtos.size() == 1, "DTO projection should return one row");
    check(dtos[0].software_id == "bash", "DTO should project software ID");
    check(dtos[0].instance_id == installed.instances[0].instance_id.value,
          "DTO should project instance ID");
    check(dtos[0].installed_version == "5.2.21-1", "DTO should project installed version");
    check(dtos[0].candidate_version.empty(), "DTO should have no candidate version");
    check(dtos[0].update_status == UpdateStatus::unknown, "DTO should project unknown update status");
    check(dtos[0].icon_name.empty(), "DTO should project empty icon metadata as supported");

    QtSoftwareListModel model;
    model.setRows(dtos);

    check(model.rowCount() == 1, "Qt model should expose one row");

    const auto roles = model.roleNames();
    check(roles.size() == 9, "Qt model should expose exactly nine stable roles");
    check(roles.value(QtSoftwareListModel::SoftwareIdRole) == "softwareId",
          "softwareId role name should be stable");
    check(roles.value(QtSoftwareListModel::InstanceIdRole) == "instanceId",
          "instanceId role name should be stable");
    check(roles.value(QtSoftwareListModel::InstalledVersionRole) == "installedVersion",
          "installedVersion role name should be stable");
    check(roles.value(QtSoftwareListModel::CandidateVersionRole) == "candidateVersion",
          "candidateVersion role name should be stable");
    check(roles.value(QtSoftwareListModel::UpdateStatusRole) == "updateStatus",
          "updateStatus role name should be stable");
    check(roles.value(QtSoftwareListModel::IconNameRole) == "iconName",
          "iconName role name should be stable");

    const QModelIndex index = model.index(0, 0);
    check(index.isValid(), "Qt row index should be valid");
    check(model.data(index, QtSoftwareListModel::SoftwareIdRole).toString() == "bash",
          "Qt softwareId should match installed software ID");
    check(model.data(index, QtSoftwareListModel::InstanceIdRole).toString() ==
              installed.instances[0].instance_id.value,
          "Qt instanceId should match stable instance ID");
    check(model.data(index, QtSoftwareListModel::InstalledVersionRole).toString() == "5.2.21-1",
          "Qt installedVersion should expose opaque installed version");
    check(model.data(index, QtSoftwareListModel::CandidateVersionRole).toString().isEmpty(),
          "Qt candidateVersion should remain empty without a candidate");
    check(model.data(index, QtSoftwareListModel::UpdateStatusRole).toString() == "unknown",
          "Qt updateStatus should remain unknown without a candidate");
    check(model.data(index, QtSoftwareListModel::IconNameRole).toString().isEmpty(),
          "Qt iconName should remain empty as actually supported");

    check(!std::filesystem::exists(db_lock), "db.lck must not exist after read path");
    check(!std::filesystem::exists(local_lock), "local db.lck must not exist after read path");
    std::cout << "PASS test_fixture_qt_integration\n";
}

int main()
{
    try {
        test_mapping_success();
        test_mapping_invalid();
        test_architecture_identity();
        test_no_update_candidates();
        test_empty_candidate_discovery();
        test_fixture_enumeration();
        test_fixture_reconciliation_projection();
        test_fixture_qt_integration();
        std::cout << "ALL TESTS PASSED\n";
        return 0;
    } catch (const std::exception &error) {
        std::cerr << "FAIL: " << error.what() << "\n";
        return 1;
    }
}