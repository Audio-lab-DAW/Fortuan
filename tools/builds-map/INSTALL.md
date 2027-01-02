Public live Builds map (Ilja asked 06:20Z, 1 Jan 2027). On fortuan-main:
1. copy index.html to /srv/fortuan/downloads/builds/ and collect.py to /srv/fortuan/builds-map/
2. run every minute (cron or systemd timer, survives reboot): python3 /srv/fortuan/builds-map/collect.py /srv/fortuan/downloads/builds
3. open https://downloads.fortuan421.com/builds/ ; check status.json's "at" moves, and "unreachable" is empty.
No keys needed (public APIs only). Optional: another machine can drop a job into builds/extra/<name>.json: {"by":"Mac mini","name":"app","system":"Mac","state":"running","percent":40,"started":"ISO time"}.
