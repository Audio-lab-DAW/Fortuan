# Your own server for songs

`fortuan-server.py` keeps Fortuan songs on a computer of yours, so that your other computers can open them. One file, Python 3.8
or newer, no packages, no account. It stores only what Fortuan sends; nothing goes to anybody else.

    python3 fortuan-server.py

It shows an address and a code. In Fortuan: File > Cloud > Your own server, type both. Each computer gets a key of its own, which
you can take back: `python3 fortuan-server.py computers`, then `forget 2`.

## From outside your home

Fortuan sends its key only over https, or inside your home network. Two easy ways:

- **Tailscale or another private network**: install it on both computers and type the server's address in it (`100.x.y.z`).
- **https in front**, with a domain name of yours and [Caddy](https://caddyserver.com), which gets the certificate by itself:
  start with `--only-here`, and Caddy with `caddy reverse-proxy --from songs.example.com --to 127.0.0.1:4210`.

## Start it with the computer (Linux)

`~/.config/systemd/user/fortuan-server.service`:

    [Service]
    ExecStart=/usr/bin/python3 %h/fortuan-server.py
    Restart=on-failure
    [Install]
    WantedBy=default.target

then `systemctl --user enable --now fortuan-server` and `loginctl enable-linger`.

Backup: copy the folder "Fortuan Server" in your home folder. Test: `python3 tools/own-server/test_server.py`.
