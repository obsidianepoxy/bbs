# bbs

A tiny telnet bulletin board. One C file, no dependencies.

**Site:** https://obsidianepoxy.github.io/bbs/

```
$ cc -O2 -o bbs bbs.c
$ ./bbs 2323
bbs listening on port 2323 — telnet localhost 2323
```

Then call it from another terminal: `telnet localhost 2323` (or `nc localhost 2323`).

## What you get

- an ANSI banner and a login name
- **[M]** the message board, stored in `board.txt`
- **[P]** post a message
- **[W]** who is online (a plain text file, `who.txt`)
- **[G]** a door game: guess the number, 1 to 100
- **[Q]** log off

Each caller gets a forked process, so two people can be in there at once.

## Notes

- It speaks just enough telnet to survive real telnet clients: IAC sequences are stripped.
- Messages are kept in `board.txt` next to the binary, one per line: `timestamp|name|text`.
- No auth, no database, no config. It is a 1994 program that still compiles.

## License

MIT
