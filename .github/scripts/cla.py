import base64
import hashlib
import html
import json
import os
from pathlib import Path
import sys
from urllib.error import HTTPError
from urllib.parse import quote
from urllib.request import Request, urlopen


CONTEXT = "Azoth CLA v2"
BRANCH = "cla-signatures"
COMMITS = """
query($owner: String!, $repo: String!, $number: Int!, $after: String) {
  repository(owner: $owner, name: $repo) {
    pullRequest(number: $number) {
      headRefOid
      commits(first: 100, after: $after) {
        totalCount nodes { commit { id oid } }
        pageInfo { hasNextPage endCursor }
      }
    }
  }
}
"""
AUTHORS = """
query($id: ID!, $after: String) {
  node(id: $id) {
    ... on Commit {
      authors(first: 100, after: $after) {
        totalCount nodes { user { databaseId login } }
        pageInfo { hasNextPage endCursor }
      }
    }
  }
}
"""
COMMENT = """
query($id: ID!) {
  node(id: $id) {
    ... on IssueComment { id body lastEditedAt }
  }
}
"""
RECORD = """
mutation($input: CreateCommitOnBranchInput!) {
  createCommitOnBranch(input: $input) { commit { oid } }
}
"""


class CheckError(RuntimeError):
    pass


class ApiError(CheckError):
    def __init__(self, status):
        self.status = status
        super().__init__(f"GitHub API returned HTTP {status}")


class GitHub:
    def __init__(self, token):
        self.token = token

    def request(self, method, path, body=None):
        request = Request(
            "https://api.github.com" + path,
            data=None if body is None else json.dumps(body).encode(),
            method=method,
            headers={"Authorization": "Bearer " + self.token,
                     "Accept": "application/vnd.github+json",
                     "Content-Type": "application/json",
                     "X-GitHub-Api-Version": "2022-11-28"},
        )
        try:
            with urlopen(request, timeout=30) as response:
                return json.load(response)
        except HTTPError as error:
            raise ApiError(error.code) from None

    def graphql(self, query, variables):
        response = self.request("POST", "/graphql", {"query": query, "variables": variables})
        if response.get("errors") or not response.get("data"):
            raise CheckError("GitHub GraphQL request failed")
        return response["data"]

    def pages(self, path):
        page = 1
        while True:
            separator = "&" if "?" in path else "?"
            entries = self.request("GET", f"{path}{separator}per_page=100&page={page}")
            if not isinstance(entries, list):
                raise CheckError("Invalid GitHub page")
            yield from entries
            if len(entries) < 100:
                return
            page += 1


def sentence(digest):
    return ("I have read and agree to the Azoth Contributor License Agreement version 2.0 "
            f"(SHA-256: {digest}). I hereby assign the rights described in that Agreement "
            "to the Licensor it names and electronically sign it for this pull request.")


def connection(fetch):
    after = None
    seen = set()
    total = None
    count = 0
    while True:
        page = fetch(after)
        if total is None:
            total = page["totalCount"]
        if total != page["totalCount"]:
            raise CheckError("GitHub connection changed during pagination")
        nodes = page["nodes"]
        count += len(nodes)
        yield from nodes
        info = page["pageInfo"]
        if not info["hasNextPage"]:
            if count != total:
                raise CheckError("GitHub returned an incomplete connection")
            return
        after = info["endCursor"]
        if not nodes or not after or after in seen:
            raise CheckError("GitHub pagination did not advance")
        seen.add(after)


def account(api, user):
    if not user or not user.get("login"):
        raise CheckError("An author has no identifiable GitHub account")
    login = user["login"]
    if len(login) > 39 or not login.isascii() or not login.replace("-", "").isalnum():
        raise CheckError("Bot or invalid GitHub account cannot sign")
    identity = api.request("GET", "/users/" + login)
    identifier = user.get("databaseId", user.get("id"))
    if identity.get("type") != "User" or identity.get("id") != identifier:
        raise CheckError("Unknown or bot account cannot sign")
    return identity


def contributors(api, repo, pull):
    owner, name = repo.split("/")
    required = {}

    def add(user):
        identifier = None if not user else user.get("databaseId", user.get("id"))
        if identifier not in required:
            identity = account(api, user)
            required[identity["id"]] = identity

    add(pull["user"])

    def commits(after):
        response = api.graphql(COMMITS, {"owner": owner, "repo": name,
                                        "number": pull["number"], "after": after})
        current = response["repository"]["pullRequest"]
        if current["headRefOid"] != pull["head"]["sha"]:
            raise CheckError("Pull request HEAD changed")
        return current["commits"]

    count = 0
    seen = set()
    for entry in connection(commits):
        commit = entry["commit"]
        if commit["oid"] in seen:
            raise CheckError("Duplicate commit during pagination")
        seen.add(commit["oid"])
        count += 1

        def authors(after):
            return api.graphql(AUTHORS, {"id": commit["id"], "after": after})["node"]["authors"]

        author_count = 0
        for author in connection(authors):
            add(author["user"])
            author_count += 1
        if not author_count:
            raise CheckError("Commit has no identifiable authors")
    if not count or count != pull["commits"]:
        raise CheckError("Incomplete pull request commit inventory")
    return required


def signing_details(comment, digest):
    if not comment.get("created_at") or comment["created_at"] != comment.get("updated_at"):
        return None
    lines = comment.get("body", "").splitlines()
    if len(lines) not in (3, 4) or lines[0] != sentence(digest):
        return None
    if not lines[1].startswith("Legal name: ") or not lines[2].startswith("Capacity: "):
        return None
    legal_name = lines[1][12:].strip()
    capacity = lines[2][10:]
    if not legal_name or len(legal_name) > 300:
        return None
    entity = None
    if capacity == "entity" and len(lines) == 4 and lines[3].startswith("Entity: "):
        entity = lines[3][8:].strip()
        if not entity or len(entity) > 300:
            return None
    elif capacity != "individual" or len(lines) != 3:
        return None
    return {"legal_name": legal_name, "capacity": capacity, "entity": entity}


def signatures(api, repo, pull, required, agreement):
    digest = hashlib.sha256(agreement).hexdigest()
    accepted = {}
    for comment in api.pages(f"/repos/{repo}/issues/{pull['number']}/comments"):
        user = comment.get("user") or {}
        identifier = user.get("id")
        if identifier not in required or user.get("type") != "User":
            continue
        details = signing_details(comment, digest)
        if details is None:
            continue
        current = api.graphql(COMMENT, {"id": comment["node_id"]})["node"]
        if (not current or current["id"] != comment["node_id"]
                or current["body"] != comment["body"] or current["lastEditedAt"] is not None):
            continue
        receipt = {
            "version": "2.0", "agreement_sha256": digest,
            "agreement": agreement.decode("utf-8"),
            "repository": repo, "repository_id": pull["base"]["repo"]["id"],
            "pull_request": pull["number"], "pull_request_url": pull["html_url"],
            "account_id": identifier, "account_login": user["login"],
            "account_node_id": user["node_id"],
            "comment_id": comment["id"], "comment_url": comment["html_url"],
            "signed_at": comment["created_at"], "comment_body": comment["body"],
            **details,
        }
        if identifier not in accepted or comment["id"] < accepted[identifier]["comment_id"]:
            accepted[identifier] = receipt
    missing = required.keys() - accepted.keys()
    if missing:
        names = ", ".join(sorted(required[identifier]["login"] for identifier in missing))
        raise CheckError("Missing current, unchanged signatures: " + names)
    return accepted


def signed_receipt(receipt):
    renamed = {"repository", "account_login", "pull_request_url", "comment_url"}
    return {key: value for key, value in receipt.items() if key not in renamed}


def persist(api, repo, trusted_sha, receipts):
    prefix = f"/repos/{repo}"
    for attempt in range(3):
        try:
            branch = api.request("GET", prefix + "/git/ref/heads/" + BRANCH)
        except ApiError as error:
            if error.status != 404:
                raise
            try:
                api.request("POST", prefix + "/git/refs", {"ref": "refs/heads/" + BRANCH,
                                                           "sha": trusted_sha})
            except ApiError as race:
                if race.status != 422:
                    raise
            branch = api.request("GET", prefix + "/git/ref/heads/" + BRANCH)
        head = branch["object"]["sha"]
        additions = []
        for receipt in receipts.values():
            path = (f"signatures/version2/{receipt['agreement_sha256']}/"
                    f"{receipt['repository_id']}/{receipt['pull_request']}/"
                    f"{receipt['account_id']}/{receipt['comment_id']}.json")
            content = (json.dumps(receipt, ensure_ascii=False, sort_keys=True, indent=2) + "\n").encode()
            try:
                stored = api.request("GET", prefix + "/contents/" + path + "?ref=" + quote(head))
            except ApiError as error:
                if error.status != 404:
                    raise
                additions.append({"path": path, "contents": base64.b64encode(content).decode()})
                continue
            if stored.get("encoding") != "base64":
                raise CheckError("Existing signature receipt cannot be read")
            try:
                original = json.loads(base64.b64decode(stored["content"]))
            except (ValueError, TypeError):
                raise CheckError("Existing signature receipt is invalid. Historical records were preserved") from None
            if not isinstance(original, dict) or signed_receipt(original) != signed_receipt(receipt):
                raise CheckError("Existing signature receipt differs. Historical records were preserved")
        if not additions:
            return
        try:
            response = api.graphql(RECORD, {"input": {
                "branch": {"repositoryNameWithOwner": repo, "branchName": BRANCH},
                "expectedHeadOid": head,
                "message": {"headline": "Record CLA signatures"},
                "fileChanges": {"additions": additions},
            }})
            if not response.get("createCommitOnBranch", {}).get("commit", {}).get("oid"):
                raise CheckError("GitHub did not confirm signature persistence")
            return
        except CheckError:
            if attempt == 2:
                raise
    raise CheckError("Signature persistence failed")


def status(api, repo, sha, state, description):
    api.request("POST", f"/repos/{repo}/statuses/{sha}", {
        "state": state, "context": CONTEXT, "description": description,
        "target_url": f"https://github.com/{repo}/actions/runs/{os.environ.get('GITHUB_RUN_ID', '')}",
    })


def pull_identity(pull):
    return (pull["number"], pull["head"]["sha"], pull["base"]["sha"], pull["user"]["id"])


def head_pulls(api, repo, head):
    return {pull["number"]: pull_identity(pull)
            for pull in api.pages(f"/repos/{repo}/pulls?state=open")
            if pull["state"] == "open" and pull["head"]["sha"] == head}


def base_document(api, repo, pull, name):
    document = api.request("GET", f"/repos/{repo}/contents/{name}?ref={quote(pull['base']['sha'])}")
    if document.get("encoding") != "base64":
        raise CheckError("Cannot read the agreement from the pull request base")
    return base64.b64decode(document["content"])


def show_agreement(summary, pull, agreement):
    digest = hashlib.sha256(agreement).hexdigest()
    summary.write(f"### Pull request {pull['number']}\n\nSHA-256: {digest}\n\n")
    summary.write("Post a new, unchanged comment on this pull request beginning with:\n\n")
    summary.write("    " + sentence(digest) + "\n\n")
    summary.write("Then add Legal name: followed by your full legal name and Capacity: individual "
                  "or Capacity: entity on separate lines. For entity capacity, add Entity: followed "
                  "by its legal name. All identified authors must sign.\n\n")
    summary.write("<details><summary>Exact agreement</summary><pre>" +
                  html.escape(agreement.decode("utf-8")) + "</pre></details>\n\n")


def verify(api, repo, number, summary=None):
    pull = api.request("GET", f"/repos/{repo}/pulls/{number}")
    head = pull["head"]["sha"]
    try:
        status(api, repo, head, "pending", "Verifying contributor signatures")
        inventory = head_pulls(api, repo, head)
        if not inventory or (pull["state"] == "open" and inventory.get(number) != pull_identity(pull)):
            raise CheckError("Open pull requests changed or are unavailable")
        checked = []
        for related in sorted(inventory):
            current = api.request("GET", f"/repos/{repo}/pulls/{related}")
            if current["state"] != "open" or pull_identity(current) != inventory[related]:
                raise CheckError("Pull request changed during verification")
            agreement = base_document(api, repo, current, "CLA.md")
            lines = agreement.splitlines()

            if (lines[:3] != [b"# Azoth Contributor License Agreement", b"", b"Version 2.0"]
                    or any(line.startswith(b"Version ") for line in lines[3:])):
                raise CheckError("Invalid or unsupported CLA version header")

            instructions = base_document(api, repo, current, "CLA-SIGNING.md").decode("utf-8")
            if sentence(hashlib.sha256(agreement).hexdigest()) not in instructions:
                raise CheckError("Signing instructions do not match the current agreement")
            if summary is not None:
                show_agreement(summary, current, agreement)
            required = contributors(api, repo, current)
            receipts = signatures(api, repo, current, required, agreement)
            checked.append((current, agreement, required, receipts))

        for current, _, _, receipts in checked:
            persist(api, repo, current["base"]["sha"], receipts)

        for current, agreement, required, receipts in checked:
            if signatures(api, repo, current, required, agreement) != receipts:
                raise CheckError("Signing comments changed during verification")
            latest = api.request("GET", f"/repos/{repo}/pulls/{current['number']}")
            if latest["state"] != "open" or pull_identity(latest) != pull_identity(current):
                raise CheckError("Pull request changed during verification")

        if head_pulls(api, repo, head) != inventory:
            raise CheckError("Pull requests sharing this commit changed during verification")
        status(api, repo, head, "success", "All identified contributors signed. Receipts recorded")
        return sum(len(receipts) for _, _, _, receipts in checked)
    except Exception:
        try:
            status(api, repo, head, "failure", "CLA verification failed. See workflow summary")
        except Exception:
            print("Could not publish failure status", file=sys.stderr)
        raise


def reconcile(api, repo, number, summary=None):
    trigger = api.request("GET", f"/repos/{repo}/pulls/{number}") if number is not None else None
    groups = {}
    for pull in api.pages(f"/repos/{repo}/pulls?state=open"):
        groups.setdefault(pull["head"]["sha"], pull["number"])
    if trigger is not None and trigger["head"]["sha"] not in groups:
        status(api, repo, trigger["head"]["sha"], "failure", "No open pull request has a verified CLA")
    failures = []
    count = 0
    for representative in groups.values():
        try:
            count += verify(api, repo, representative, summary)
        except Exception as error:
            failures.append(f"Pull request {representative}: {error}")
    if failures:
        raise CheckError("\n".join(failures))
    return count


def main():
    repo = os.environ["GITHUB_REPOSITORY"]
    event_name = os.environ["GITHUB_EVENT_NAME"]
    event = json.loads(Path(os.environ["GITHUB_EVENT_PATH"]).read_text())
    if event_name == "push":
        number = None
    elif event_name == "pull_request_target":
        number = event["pull_request"]["number"]
    elif event_name == "issue_comment":
        if "pull_request" not in event["issue"]:
            return 0
        number = event["issue"]["number"]
    else:
        raise CheckError("Unsupported workflow event")
    code = 1
    with Path(os.environ["GITHUB_STEP_SUMMARY"]).open("a") as summary:
        summary.write(f"## {CONTEXT}\n\n")
        try:
            count = reconcile(GitHub(os.environ["GITHUB_TOKEN"]), repo, number, summary)
            outcome = f"Verified and recorded {count} contributor signatures"
            code = 0
        except Exception as error:
            outcome = str(error)
        summary.write(html.escape(outcome) + "\n")
    return code


if __name__ == "__main__":
    sys.exit(main())
