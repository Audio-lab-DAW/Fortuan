#!/usr/bin/env python3
"""Is the newest release newer than the Microsoft Store's copy, with nothing waiting there? Writes publish=yes|no to
$GITHUB_OUTPUT. It only reads: the submitting is msstore's job (store-package.yml), and msstore DELETES a waiting
submission, so this must say no while one is in certification or is a draft made by hand.

  python3 tools/store/store_due.py fortuan-1.869-build1733      (STORE_TENANT_ID, STORE_CLIENT_ID, STORE_CLIENT_SECRET)
"""
import json, os, re, sys, urllib.parse, urllib.request

APP = '9P05V47HX6KB'   # Partner Center > Fortuan > Product identity
API = 'https://manage.devcenter.microsoft.com'
FAILED = {'CommitFailed', 'PreProcessingFailed', 'CertificationFailed', 'ReleaseFailed', 'PublishFailed', 'Canceled'}


def version(text):
    return tuple(int(n) for n in text.split('.'))[:3]


def newest(submission):
    return max((version(p['version']) for p in submission.get('applicationPackages', [])
                if p.get('version') and p.get('fileStatus') != 'PendingDelete'), default=(0,))


def decide(tag, get):
    """(publish, why, broken, live: the Store's version once it has this release). get(path) reads one object of the submission API below the app."""
    m = re.fullmatch(r'fortuan-(\d+\.\d+)-build(\d+)', tag)
    if not m:
        raise SystemExit(f'unexpected release {tag}')
    want = version(f'{m[1]}.{m[2]}')
    app = get('')
    published = app.get('lastPublishedApplicationSubmission')
    if not published:
        return False, 'the Store has no published submission yet', True, ''
    there = newest(get(f"/submissions/{published['id']}"))
    if want <= there:
        return False, f'the Store already has {tag} or newer', False, '.'.join(map(str, there))
    pending = app.get('pendingApplicationSubmission')
    if not pending:
        return True, f'{tag} is newer than the Store copy', False, ''
    status = get(f"/submissions/{pending['id']}/status").get('status')
    if status in FAILED:
        if want > newest(get(f"/submissions/{pending['id']}")):
            return True, f'the waiting submission failed ({status}); {tag} replaces it', False, ''
        return False, f'{tag} failed in the Store ({status}): read why in Partner Center', True, ''
    if status == 'PendingCommit':
        return False, 'a draft submission is open in Partner Center: submit or delete it there', True, ''
    return False, f'a submission is still in the Store\'s hands ({status}); tried again tomorrow', False, ''


def main():
    env = os.environ
    say = print
    if not all(env.get(k) for k in ('STORE_TENANT_ID', 'STORE_CLIENT_ID', 'STORE_CLIENT_SECRET')):
        publish, why, broken = False, 'the Store secrets are not set (docs/store-listing.md, "Automatic updates")', False
        live = ''
    else:
        form = urllib.parse.urlencode({'grant_type': 'client_credentials', 'client_id': env['STORE_CLIENT_ID'],
                                       'client_secret': env['STORE_CLIENT_SECRET'], 'resource': API}).encode()
        url = f"https://login.microsoftonline.com/{env['STORE_TENANT_ID']}/oauth2/token"
        with urllib.request.urlopen(url, form, timeout=60) as r:
            token = json.load(r)['access_token']

        def get(path):
            req = urllib.request.Request(f'{API}/v1.0/my/applications/{APP}{path}',
                                         headers={'Authorization': f'Bearer {token}'})
            with urllib.request.urlopen(req, timeout=120) as r:
                return json.load(r)

        publish, why, broken, live = decide(sys.argv[1], get)
    say(why)
    if env.get('GITHUB_OUTPUT'):
        with open(env['GITHUB_OUTPUT'], 'a') as f:
            f.write(f"publish={'yes' if publish else 'no'}\nlive={live}\n")
    if env.get('GITHUB_STEP_SUMMARY'):
        with open(env['GITHUB_STEP_SUMMARY'], 'a') as f:
            f.write(f'Microsoft Store: {why}\n')
    if broken and not env.get('STORE_QUIET'):
        sys.exit(1)   # a red run, so GitHub mails the owner


if __name__ == '__main__':
    main()
