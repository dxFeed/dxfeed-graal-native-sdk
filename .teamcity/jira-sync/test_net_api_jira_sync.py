"""
The tests of net_api_jira_sync.py: the configuration of the .NET API on the engine of test_cxx_api_jira_sync.py, the
separate issue property and Jira versions of the .NET repository, and its first release with a "v" tag after the
releases tagged without it (python3 -m unittest in this directory).
"""

import datetime
import io
import unittest

import github_jira_sync as engine
import net_api_jira_sync as net
from github_jira_sync import IN_DEVELOPMENT, RESOLVED, WAITING_FOR_BUILD, WAITING_FOR_REVIEW
from test_cxx_api_jira_sync import NOW, FakeMailer, FakeServer, pull_request, release

NET_REPOSITORY = "dxFeed/dxfeed-graal-net-api"


def net_pull_request(number, title, **kwargs):
    return pull_request(number, title, repository=NET_REPOSITORY, **kwargs)


class NetSyncTest(unittest.TestCase):
    def setUp(self):
        self.server = FakeServer(NET_REPOSITORY, "net-api-github-sync")
        self.out = io.StringIO()

    def run_sync(self, mailer=None):
        log = engine.Log(self.out)
        github = engine.GitHub(self.server, None, net.CONFIG)
        jira = engine.Jira(self.server, "https://jira.test", "token", net.CONFIG)
        return engine.Sync(net.CONFIG, github, jira, log, False, since=NOW - datetime.timedelta(hours=48),
                           mailer=mailer).run()

    def status_of(self, key):
        return self.server.issues[key]["status"]["id"]

    def fix_version_names(self, key):
        names = {version["id"]: version["name"] for version in self.server.versions}
        return [names[i] for i in self.server.issues[key]["fixVersions"]]

    def version(self, version_id):
        return next(version for version in self.server.versions if version["id"] == version_id)

    def released_net_and_rust_versions(self):
        self.server.version("300", "graal-rust-api v0.5.0", True)
        self.server.version("400", "graal-net-api v3.0.1", True)

    def test_opened_pr_is_remembered_in_the_net_property(self):
        self.server.issue("MDAPI-1", IN_DEVELOPMENT)
        self.server.pulls = [net_pull_request(5, "[MDAPI-1][.NET] X")]

        self.run_sync()

        self.assertEqual(WAITING_FOR_REVIEW, self.status_of("MDAPI-1"))
        self.assertEqual({"opened": [5]}, self.server.issues["MDAPI-1"]["property"])
        self.assertIn(("PUT", "issue/MDAPI-1/properties/net-api-github-sync"),
                      [(method, path) for method, path, body in self.server.changes])
        self.assertEqual({}, self.server.issues["MDAPI-1"]["properties"])  # the C++ property is not touched

    def test_merge_keeps_the_net_placeholder(self):
        self.released_net_and_rust_versions()
        self.server.version("401", "graal-net-api v3.1.0", False)
        self.server.issue("MDAPI-1", WAITING_FOR_REVIEW, prop={"opened": [5]}, fix_versions=["401"])
        self.server.pulls = [net_pull_request(5, "[MDAPI-1][.NET] X", state="closed",
                                              merged_at="2026-10-05T10:00:00Z")]

        self.run_sync()

        self.assertEqual(WAITING_FOR_BUILD, self.status_of("MDAPI-1"))
        self.assertEqual(["graal-net-api v3.1.0"], self.fix_version_names("MDAPI-1"))

    def test_first_v_release_after_the_unprefixed_tags(self):
        # The releases up to 3.0.1 are tagged without "v": they are not GitHub releases of the sync, and the first
        # "v" release has no previous one to compare its commits with.
        self.released_net_and_rust_versions()
        self.server.version("401", "graal-net-api v3.1.0", False)
        self.server.issue("MDAPI-1", WAITING_FOR_BUILD, fix_versions=["401"])
        self.server.releases = [release("v3.1.0", repository=NET_REPOSITORY),
                                release("3.0.1", published_at="2026-08-11T10:00:00Z", repository=NET_REPOSITORY)]
        mailer = FakeMailer()

        self.assertEqual(0, self.run_sync(mailer))

        self.assertEqual(RESOLVED, self.status_of("MDAPI-1"))
        self.assertEqual(("graal-net-api v3.1.0", True), (self.version("401")["name"], self.version("401")["released"]))
        subject, body_html, text = mailer.sent[0]
        self.assertEqual("[release][DXFNET] dxFeed Graal .NET API v3.1.0", subject)
        self.assertIn("https://dxfeed.github.io/dxfeed-graal-net-api/", text)


if __name__ == "__main__":
    unittest.main()
