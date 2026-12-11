# SPDX-License-Identifier: MIT
"""Release decisions use API-shaped data; no network or publication in tests."""
import copy
import importlib.util
from pathlib import Path
import unittest
from unittest.mock import patch

spec = importlib.util.spec_from_file_location("release_gate", Path(__file__).parents[1] / "release_gate.py")
gate = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gate)


class ReleaseGateTest(unittest.TestCase):
    def setUp(self):
        self.sha = "a" * 40
        self.run = {"event": "push", "status": "completed", "conclusion": "success",
                    "head_branch": "main", "head_sha": self.sha,
                    "path": ".github/workflows/ci.yml",
                    "repository": {"full_name": gate.REPOSITORY},
                    "head_repository": {"full_name": gate.REPOSITORY}}
        self.pr = {"merged": True, "state": "closed", "merged_at": "2026-12-10T00:00:00Z",
                   "merge_commit_sha": self.sha,
                   "base": {"ref": "main", "repo": {"full_name": gate.REPOSITORY}}}

    def validate(self, **changes):
        values = dict(repository=gate.REPOSITORY, sha=self.sha, version="v0.1.0",
                      runs=[self.run], prs=[self.pr], tags=["v1.2.0"], releases=[])
        values.update(changes)
        return gate.validate(**values)

    def test_exact_merged_main_push_passes(self):
        self.validate()

    def test_legacy_version_reset_preserves_duplicate_guard(self):
        self.validate(tags=["v1.1.0", "v1.2.0"])
        with self.assertRaises(ValueError):
            self.validate(tags=["v1.1.0", "v1.2.0", "v0.1.0"])
        with self.assertRaises(ValueError):
            self.validate(tags=["v1.3.0"])

    def test_repository_and_revision_rejected(self):
        for change in ({"repository": "fork/aether"}, {"sha": "a" * 7}, {"sha": "b" * 40}):
            with self.subTest(change=change), self.assertRaises(ValueError):
                self.validate(**change)

    def test_ci_requires_exact_origin_event_state_path(self):
        for key, value in (("event", "pull_request"), ("event", "workflow_dispatch"),
                           ("status", "in_progress"), ("conclusion", "failure"),
                           ("head_branch", "feature"), ("head_sha", "b" * 40),
                           ("path", ".github/workflows/other.yml"),
                           ("repository", {"full_name": "fork/aether"}),
                           ("head_repository", {"full_name": "fork/aether"})):
            with self.subTest(key=key, value=value), self.assertRaises(ValueError):
                run = copy.deepcopy(self.run)
                run[key] = value
                self.validate(runs=[run])

    def test_pr_requires_genuine_merge_exact_sha_and_base(self):
        for key, value in (("merged", False), ("state", "open"), ("merged_at", None),
                           ("merge_commit_sha", "b" * 40),
                           ("base", {"ref": "feature", "repo": {"full_name": gate.REPOSITORY}}),
                           ("base", {"ref": "main", "repo": {"full_name": "fork/aether"}})):
            with self.subTest(key=key, value=value), self.assertRaises(ValueError):
                pr = copy.deepcopy(self.pr)
                pr[key] = value
                self.validate(prs=[pr])

    def test_direct_push_without_merged_pr_is_rejected(self):
        with self.assertRaises(ValueError):
            self.validate(prs=[])

    def test_missing_ci_rejected(self):
        with self.assertRaises(ValueError):
            self.validate(runs=[])

    def test_duplicate_tag_and_draft_release_rejected(self):
        for change in ({"tags": ["v0.1.0"]},
                       {"releases": [{"tag_name": "v0.1.0", "draft": True}]},
                       {"tags": ["v2.1.0"]}, {"tags": ["v10.0.0"]}):
            with self.subTest(change=change), self.assertRaises(ValueError):
                self.validate(**change)

    def test_semver_strict(self):
        for version in ("2.0.0", "v02.0.0", "v2.0", "v2.0.0-rc.1", "v2.0.0\n", "v2.0.0;echo x"):
            with self.subTest(version=version), self.assertRaises(ValueError):
                self.validate(version=version)

    def test_trigger_without_authorization_does_not_call_command(self):
        with patch("sys.argv", ["release_gate.py", "trigger", "--sha", self.sha]), \
                patch.object(gate, "command") as command, self.assertRaises(ValueError):
            gate.main()
        command.assert_not_called()

    def test_trigger_passes_literal_sha_only_with_authorization(self):
        with patch("sys.argv", ["release_gate.py", "trigger", "--sha", self.sha, "--authorize-dispatch"]), \
                patch.object(gate, "exact_revision", return_value=self.sha), \
                patch.object(gate, "command", return_value="queued") as command:
            gate.main()
        command.assert_called_once_with("gh", "workflow", "run", "release.yml", "--repo", gate.REPOSITORY,
                                        "--ref", "main", "-f", f"sha={self.sha}", "-f", "authorize=true")


if __name__ == "__main__":
    unittest.main()
