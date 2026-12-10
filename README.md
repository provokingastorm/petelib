# petelib
A library of game functionality for games built on raylib

## In-game command console

Include `petelib_console.h` (or `petelib.h`) and keep one
`pl_console_t` alive for the game session. Register callbacks during setup:

```c
static void echo(pl_console_t *console, int argc, const char *const *argv, void *user)
{
    (void)user;
    pl_console_print(console, argc == 1 ? argv[0] : "Usage: echo <message>");
}

static pl_console_t console;

// During game setup:
pl_console_init(&console);
pl_console_register(&console, "echo", echo, NULL);
```

Call `pl_console_update(&console)` once per frame before reading gameplay
input. When it returns true, skip gameplay input for that frame. Call
`pl_console_draw(&console)` last, inside your usual drawing block and outside
camera and scissor modes.

Press the grave/tilde key to open or close the console. Try
`echo "hello world"` and press Enter. Up and Down recall recent commands.
Arguments support single and double quotes. Command history is kept in memory
for the current session, up to 32 entries.
