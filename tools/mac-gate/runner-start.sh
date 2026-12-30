#!/bin/bash
# GitHub's runner calls this before each job (ACTIONS_RUNNER_HOOK_JOB_STARTED in ~/actions-runner/.env).
exec /usr/bin/python3 "$HOME/.fortuan-gate/gate.py" runner-start
