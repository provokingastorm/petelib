/* In-game command prompt. Update it before gameplay input and draw it last. */
#ifndef PETELIB_CONSOLE_H
#define PETELIB_CONSOLE_H

#include <stdbool.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PLIB_CONSOLE_MAX_COMMANDS 64
#define PLIB_CONSOLE_MAX_NAME 32
#define PLIB_CONSOLE_LINE_SIZE 256
#define PLIB_CONSOLE_MAX_ARGS 16
#define PLIB_CONSOLE_HISTORY_SIZE 32
#define PLIB_CONSOLE_OUTPUT_SIZE 32

    typedef struct plib_console_s plib_console_t;

    /* argv excludes the command name and is valid only during the callback. */
    typedef void (*plib_console_command_fn)(plib_console_t *console, int argc,
                                          const char *const *argv, void *user);

    typedef struct plib_console_command_s
    {
        char name[PLIB_CONSOLE_MAX_NAME];
        plib_console_command_fn call;
        void *user;
    } plib_console_command_t;

    /* Caller-owned storage. Treat fields as private. */
    struct plib_console_s
    {
        plib_console_command_t commands[PLIB_CONSOLE_MAX_COMMANDS];
        char input[PLIB_CONSOLE_LINE_SIZE];
        char draft[PLIB_CONSOLE_LINE_SIZE];
        char history[PLIB_CONSOLE_HISTORY_SIZE][PLIB_CONSOLE_LINE_SIZE];
        char output[PLIB_CONSOLE_OUTPUT_SIZE][PLIB_CONSOLE_LINE_SIZE];
        int command_count;
        int history_next;
        int history_count;
        int history_offset;
        int output_next;
        int output_count;
        bool is_open;
    };

    void plib_console_init(plib_console_t *console);

    /* Names are case sensitive and use letters, digits, '_' or '-'.
     * Registering an existing name replaces its callback and user pointer.
     * Returns false on invalid input or when the command table is full. */
    bool plib_console_register(plib_console_t *console, const char *name,
                             plib_console_command_fn call, void *user);

    /* Runs a line and returns true if it dispatches a command. Whitespace
     * separates words, quotes group them, and argv[argc] is NULL.
     * Use backslash to escape whitespace, quotes, or another backslash
     * outside single quotes. No raylib window is required. */
    bool plib_console_execute(plib_console_t *console, const char *line);

    /* Adds output up to the first newline or the line's storage limit. */
    void plib_console_print(plib_console_t *console, const char *line);

    /* Call once per frame. Returns true when the console owns keyboard input,
     * including the frame it closes. Tilde toggles, Up/Down recall history,
     * Backspace edits, and Enter runs the line. */
    bool plib_console_update(plib_console_t *console);

    /* Call inside BeginDrawing/EndDrawing to draw the overlay when open. */
    void plib_console_draw(const plib_console_t *console);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_CONSOLE_H */
