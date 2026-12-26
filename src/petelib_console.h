/**
 * @file petelib_console.h
 * @brief In-game command prompt.
 *
 * Update it before gameplay input and draw it last.
 */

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

    /**
     * @brief Callback that runs a console command.
     * @param console The console running the command.
     * @param argc Number of arguments, excluding the command name.
     * @param argv The arguments.  Excludes the command name and is valid only during the callback.
     * @param user The pointer given to plib_console_register.
     */
    typedef void (*plib_console_command_fn)(plib_console_t *console, int argc,
                                          const char *const *argv, void *user);

    typedef struct plib_console_command_s
    {
        char name[PLIB_CONSOLE_MAX_NAME];
        plib_console_command_fn call;
        void *user;
        char owner[PLIB_CONSOLE_MAX_NAME]; /**< "" for commands without one */
    } plib_console_command_t;

    /** @brief Caller-owned storage.  Treat fields as private. */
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

    /**
     * @brief Initializes a closed console with no commands, history or output.
     * @param[out] console Console to initialize.
     */
    void plib_console_init(plib_console_t *console);

    /**
     * @brief Registers a command.
     *
     * Registering an existing name replaces its callback and user pointer.
     * @param console Console to add the command to.
     * @param name Command name.  Case sensitive; uses letters, digits, '_' or '-'.
     * @param call Callback that runs the command.
     * @param user Passed through to `call`.
     * @return false on invalid input or when the command table is full.
     */
    bool plib_console_register(plib_console_t *console, const char *name,
                             plib_console_command_fn call, void *user);

    /**
     * @brief Registers a command in the name of an owner, so it can be removed with it.
     *
     * A plugin that can reload registers its commands in `start` and `resume`, and calls
     * plib_console_unregister_owner in `suspend` and `stop`.  Otherwise the console would go on
     * calling code that is no longer there.
     * @param console Console to add the command to.
     * @param owner Name of the owner, for example the plugin's.  Shorter than PLIB_CONSOLE_MAX_NAME.
     * @param name Command name, as for plib_console_register.
     * @param call Callback that runs the command.
     * @param user Passed through to `call`.
     * @return false on invalid input, when the command table is full, or when the name belongs to
     *     another owner.
     */
    bool plib_console_register_owned(plib_console_t *console, const char *owner, const char *name,
                                     plib_console_command_fn call, void *user);

    /**
     * @brief Removes a command.  A command may remove itself while it runs.
     * @param console Console to remove it from.
     * @param name Command name.
     * @return false when there is no such command.
     */
    bool plib_console_unregister(plib_console_t *console, const char *name);

    /**
     * @brief Removes every command of an owner.
     * @param console Console to remove them from.
     * @param owner The owner's name.
     * @return How many were removed.
     */
    int plib_console_unregister_owner(plib_console_t *console, const char *owner);

    /**
     * @brief Runs a line.
     *
     * Whitespace separates words, quotes group them, and `argv[argc]` is NULL.  Use backslash to
     * escape whitespace, quotes, or another backslash outside single quotes.  No raylib window is
     * required.
     * @param console Console to run the line on.
     * @param line The command line.
     * @return true if it dispatches a command.
     */
    bool plib_console_execute(plib_console_t *console, const char *line);

    /**
     * @brief Adds output up to the first newline or the line's storage limit.
     * @param console Console to print to.
     * @param line Text to add.
     */
    void plib_console_print(plib_console_t *console, const char *line);

    /**
     * @brief Handles the console's keyboard input.  Call once per frame.
     *
     * Tilde toggles, Up/Down recall history, Backspace edits, and Enter runs the line.
     * @param console Console to update.
     * @return true when the console owns keyboard input, including the frame it closes.
     */
    bool plib_console_update(plib_console_t *console);

    /**
     * @brief Draws the overlay when open.  Call inside BeginDrawing/EndDrawing.
     * @param console Console to draw.
     */
    void plib_console_draw(const plib_console_t *console);

#ifdef __cplusplus
}
#endif

#endif /* PETELIB_CONSOLE_H */
