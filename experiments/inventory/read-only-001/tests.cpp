#include "flatpak_adapter.hpp"
#include "core_model.hpp"

#include <cassert>
#include <iostream>
#include <string>

using namespace ecosystem::core;
using namespace ecosystem::inventory::flatpak_readonly;

namespace {
int failures = 0;
void check(bool cond, const std::string &msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        ++failures;
    }
}
}

int main() {
    // Fixture: user + system installs of same app id in different roots.
    FlatpakFixture fixture;
    fixture.installed_refs.push_back({"org.example.App", "user", "/home/u/.local/share/flatpak", "x86_64", "stable", "flathub", "1.0"});
    fixture.installed_refs.push_back({"org.example.App", "system", "/var/lib/flatpak", "x86_64", "stable", "flathub", "1.0"});
    fixture.installed_refs.push_back({"org.example.App", "user", "/home/u/.local/share/flatpak", "aarch64", "stable", "flathub", "1.0"});
    fixture.installed_refs.push_back({"org.example.App", "user", "/home/u/.local/share/flatpak", "x86_64", "beta", "flathub", "1.0"});
    fixture.installed_refs.push_back({"org.example.App", "user", "/home/u/.local/share/flatpak", "x86_64", "stable", "fedora", "1.0"});
    fixture.icons.push_back({"org.example.App", "org.example.App.svg"});
    fixture.icons.push_back({"org.other.App", "other.png"});

    FlatpakMockAdapter adapter(fixture);

    SnapshotInputs inputs;
    inputs.source_id = "flatpak-mock";
    inputs.capture_id = "cap-1";
    inputs.generation = 7;

    auto snap = adapter.discover_instances(inputs);
    check(snap.source_id == "flatpak-mock", "source id");
    check(snap.capture_id == "cap-1", "capture id");
    check(snap.generation == 7, "generation");
    check(snap.instances.size() == 5, "five installed rows");
    check(snap.errors.empty(), "no errors for valid fixture");

    // Distinct user/system instance IDs.
    check(snap.instances[0].instance_id.value != snap.instances[1].instance_id.value,
          "user and system instance ids distinct");

    // Distinct architecture/branch/origin identity.
    check(snap.instances[0].instance_id.value != snap.instances[2].instance_id.value, "arch distinct");
    check(snap.instances[0].instance_id.value != snap.instances[3].instance_id.value, "branch distinct");
    check(snap.instances[0].instance_id.value != snap.instances[4].instance_id.value, "origin distinct");

    // Software id preserved.
    for (const auto &inst : snap.instances) {
        check(inst.software_id.value == "org.example.App", "software id");
        check(inst.version.descriptor.raw == "1.0", "version descriptive preserved");
        check(inst.icon_name == "org.example.App.svg", "icon carried from exact association");
    }

    // Icon exact ownership: exact key returns icon, no fuzzy matching.
    check(adapter.icon_for("org.example.App") == std::optional<std::string>("org.example.App.svg"),
          "icon exact match");
    check(adapter.icon_for("org.other.App") == std::optional<std::string>("other.png"),
          "icon second exact match");
    check(!adapter.icon_for("org.example").has_value(), "no fuzzy/prefix match");
    check(!adapter.icon_for("org.example.AppX").has_value(), "no fuzzy suffix match");
    check(!adapter.icon_for("").has_value(), "empty no match");

    // Update status remains unknown without explicit candidate.
    auto candSnap = adapter.discover_candidates(inputs);
    check(candSnap.candidates.empty(), "no candidates");
    auto reconciled = reconcile_snapshots(snap, candSnap);
    check(reconciled.records.size() == 5, "reconciled records");
    for (const auto &rec : reconciled.records) {
        check(rec.update_status == UpdateStatus::unknown, "update status unknown without candidate");
        check(!rec.candidate.has_value(), "no candidate attached");
    }

    // Invalid/missing source fields produce explicit error and no fabricated row.
    {
        FlatpakFixture bad;
        bad.installed_refs.push_back({"", "user", "/root", "x86_64", "stable", "flathub", "1.0"}); // missing app_id
        bad.installed_refs.push_back({"org.example.App", "", "/root", "x86_64", "stable", "flathub", "1.0"}); // missing scope
        bad.installed_refs.push_back({"org.example.App", "user", "", "x86_64", "stable", "flathub", "1.0"}); // missing root
        bad.installed_refs.push_back({"org.example.App", "user", "/root", "x86_64", "stable", "", "1.0"}); // missing origin
        bad.installed_refs.push_back({"org.example.App", "user", "/root", "", "stable", "flathub", "1.0"}); // missing architecture
        bad.installed_refs.push_back({"org.example.App", "user", "/root", "x86_64", "", "flathub", "1.0"}); // missing branch
        bad.installed_refs.push_back({"org.example.App", "remote", "/root", "x86_64", "stable", "flathub", "1.0"}); // unsupported scope
        FlatpakMockAdapter badAdapter(bad);
        auto badSnap = badAdapter.discover_instances(inputs);
        check(badSnap.instances.empty(), "no fabricated rows for invalid refs");
        check(badSnap.errors.size() == 7, "seven explicit errors");
        check(badSnap.state == SnapshotState::partial, "partial state on errors");
    }

    // Duplicate fixture identity produces error.
    {
        FlatpakFixture dup;
        dup.installed_refs.push_back({"org.example.App", "user", "/root", "x86_64", "stable", "flathub", "1.0"});
        dup.installed_refs.push_back({"org.example.App", "user", "/root", "x86_64", "stable", "flathub", "2.0"});
        FlatpakMockAdapter dupAdapter(dup);
        auto dupSnap = dupAdapter.discover_instances(inputs);
        check(dupSnap.instances.size() == 1, "only one row for duplicate");
        check(dupSnap.errors.size() == 1, "one duplicate error");
        check(dupSnap.errors[0].code == SourceErrorCode::duplicate_identity, "duplicate error code");
    }

    // Ambiguous (conflicting) icon associations fail closed regardless of input order.
    {
        FlatpakFixture conflict;
        conflict.installed_refs.push_back({"org.ambig.App", "user", "/home/u/.local/share/flatpak",
                                           "x86_64", "stable", "flathub", "1.0"});
        conflict.icons.push_back({"org.ambig.App", "first.png"});
        conflict.icons.push_back({"org.ambig.App", "second.png"});
        FlatpakMockAdapter conflictAdapter(conflict);
        check(!conflictAdapter.icon_for("org.ambig.App").has_value(),
              "conflicting icons fail closed (original order)");
        const auto conflictSnapshot = conflictAdapter.discover_instances(inputs);
        check(conflictSnapshot.instances.size() == 1,
              "ambiguous icon does not drop installed instance");
        if (conflictSnapshot.instances.size() == 1) {
            check(conflictSnapshot.instances[0].icon_name.empty(),
                  "ambiguous icon is not attached to installed instance");
        }

        // Reversed input order must yield the same fail-closed result.
        FlatpakFixture reversed;
        reversed.installed_refs = conflict.installed_refs;
        reversed.icons.push_back({"org.ambig.App", "second.png"});
        reversed.icons.push_back({"org.ambig.App", "first.png"});
        FlatpakMockAdapter reversedAdapter(reversed);
        check(!reversedAdapter.icon_for("org.ambig.App").has_value(),
              "conflicting icons fail closed (reversed order)");
        const auto reversedSnapshot = reversedAdapter.discover_instances(inputs);
        check(reversedSnapshot.instances.size() == 1,
              "reversed ambiguous icon does not drop installed instance");
        if (reversedSnapshot.instances.size() == 1) {
            check(reversedSnapshot.instances[0].icon_name.empty(),
                  "reversed ambiguous icon is not attached to installed instance");
        }
    }

    // Identical duplicate icon associations are preserved (not ambiguous).
    {
        FlatpakFixture dupIcon;
        dupIcon.icons.push_back({"org.dup.App", "same.png"});
        dupIcon.icons.push_back({"org.dup.App", "same.png"});
        FlatpakMockAdapter dupIconAdapter(dupIcon);
        check(dupIconAdapter.icon_for("org.dup.App") == std::optional<std::string>("same.png"),
              "identical duplicate icons preserved");
    }

    // No-match behavior preserved for ambiguous/conflict cases unrelated app ids.
    check(!adapter.icon_for("org.nope.App").has_value(), "no-match still nullopt");

    if (failures != 0) {
        std::cerr << failures << " test(s) failed\n";
        return 1;
    }
    std::cout << "all tests passed\n";
    return 0;
}
