#!/usr/bin/env python3
"""
Moves the MDAPI tickets of the .NET API (dxfeed-graal-net-api on GitHub) through the Jira workflow and releases the
Jira versions "graal-net-api vX.Y.Z" of its GitHub releases: github_jira_sync.py with the .NET API repository (see
there for the workflow and the environment).

Python 3.10 (the TeamCity agents), the standard library only.
"""

import sys

import github_jira_sync as engine

CONFIG = engine.RepoConfig(
    repository="dxFeed/dxfeed-graal-net-api",
    version_prefix="graal-net-api v",
    issue_property="net-api-github-sync",
    user_agent="dxfeed-graal-net-api-jira-sync",
    product="dxFeed Graal .NET API",
    mail_tag="DXFNET",
    documentation_url="https://dxfeed.github.io/dxfeed-graal-net-api/",
    component="dxfeed-graal-net-api",
)

if __name__ == "__main__":
    sys.exit(engine.main(CONFIG))
