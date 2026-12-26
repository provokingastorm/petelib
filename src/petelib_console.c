/**
 * @file petelib_console.c
 * @brief In-game command prompt and history (see petelib_console.h).
 */

#include "petelib_console.h"

#include <stddef.h>
#include <string.h>

#include "raylib.h"

void plib_console_init(plib_console_t *console)
{
    memset(console, 0, sizeof(*console));
}

static bool valid_command_char(char character)
{
    return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z') || (character >= '0' && character <= '9') || character == '_' || character == '-';
}

static plib_console_command_t *find_command(plib_console_t *console, const char *name)
{
    for (int index = 0; index < console->command_count; ++index)
    {
        if (strcmp(console->commands[index].name, name) == 0)
        {
            return &console->commands[index];
        }
    }

    return NULL;
}

bool plib_console_register(plib_console_t *console, const char *name,
                         plib_console_command_fn call, void *user)
{
    if (name == NULL || name[0] == '\0' || call == NULL)
    {
        return false;
    }

    size_t length = 0;

    while (name[length] != '\0')
    {
        if (length == PLIB_CONSOLE_MAX_NAME - 1 || !valid_command_char(name[length]))
        {
            return false;
        }

        ++length;
    }

    plib_console_command_t *command = find_command(console, name);

    if (command == NULL)
    {
        if (console->command_count == PLIB_CONSOLE_MAX_COMMANDS)
        {
            return false;
        }

        command = &console->commands[console->command_count++];

        memcpy(command->name, name, length + 1);
    }

    command->call = call;
    command->user = user;
    command->owner[0] = '\0';
    return true;
}

bool plib_console_register_owned(plib_console_t *console, const char *owner, const char *name,
                                 plib_console_command_fn call, void *user)
{
    if (owner == NULL || owner[0] == '\0' || strlen(owner) >= PLIB_CONSOLE_MAX_NAME || name == NULL)
    {
        return false;
    }

    const plib_console_command_t *const existing = find_command(console, name);

    if (existing != NULL && strcmp(existing->owner, owner) != 0)
    {
        return false;
    }

    if (!plib_console_register(console, name, call, user))
    {
        return false;
    }

    memcpy(find_command(console, name)->owner, owner, strlen(owner) + 1);
    return true;
}

static void remove_command(plib_console_t *console, int index)
{
    console->command_count -= 1;

    memmove(&console->commands[index], &console->commands[index + 1], (size_t)(console->command_count - index) * sizeof(console->commands[0]));
}

bool plib_console_unregister(plib_console_t *console, const char *name)
{
    const plib_console_command_t *const command = (name != NULL) ? find_command(console, name) : NULL;

    if (command == NULL)
    {
        return false;
    }

    remove_command(console, (int)(command - console->commands));
    return true;
}

int plib_console_unregister_owner(plib_console_t *console, const char *owner)
{
    int removed = 0;

    if (owner == NULL || owner[0] == '\0')
    {
        return 0;
    }

    for (int index = console->command_count - 1; index >= 0; --index)
    {
        if (strcmp(console->commands[index].owner, owner) == 0)
        {
            remove_command(console, index);

            removed += 1;
        }
    }

    return removed;
}

static bool utf8_continuation(char character)
{
    return ((unsigned char)character & 0xc0u) == 0x80u;
}

void plib_console_print(plib_console_t *console, const char *line)
{
    char *const output = console->output[console->output_next];
    size_t length = 0;

    while (length < PLIB_CONSOLE_LINE_SIZE - 1 && line[length] != '\0' &&
           line[length] != '\r' && line[length] != '\n')
    {
        ++length;
    }

    while (length > 0 && utf8_continuation(line[length]))
    {
        --length;
    }

    memmove(output, line, length);

    output[length] = '\0';
    console->output_next = (console->output_next + 1) % PLIB_CONSOLE_OUTPUT_SIZE;

    if (console->output_count < PLIB_CONSOLE_OUTPUT_SIZE)
    {
        ++console->output_count;
    }
}

static bool is_space(char character)
{
    return character == ' ' || (character >= '\t' && character <= '\r');
}

static bool is_quote(char character)
{
    return character == '\'' || character == '"';
}

/**
 * @brief Splits a line into words in place.
 *
 * The write cursor never overtakes the read cursor.  Consume the delimiter before writing a
 * terminator, even for a word without quotes or escapes.
 */
static const char *parse_line(char *line, const char **words, int *count)
{
    char *write = line;

    while (*line != '\0')
    {
        while (is_space(*line))
        {
            ++line;
        }

        if (*line == '\0')
        {
            break;
        }

        if (*count == PLIB_CONSOLE_MAX_ARGS + 1)
        {
            return "Too many arguments.";
        }

        words[(*count)++] = write;
        char quote = '\0';

        while (*line != '\0' && (quote != '\0' || !is_space(*line)))
        {
            const char character = *line++;

            if (character == quote)
            {
                quote = '\0';
            }
            else if (quote == '\0' && is_quote(character))
            {
                quote = character;
            }
            else if (character == '\\' && quote != '\'' &&
                     (is_space(*line) || is_quote(*line) || *line == '\\'))
            {
                *write++ = *line++;
            }
            else
            {
                *write++ = character;
            }
        }

        if (quote != '\0')
        {
            return "Unterminated quote.";
        }

        if (*line != '\0')
        {
            ++line;
        }

        *write++ = '\0';
    }

    words[*count] = NULL;
    return NULL;
}

static void remember_line(plib_console_t *console, const char *line, size_t length)
{
    const int previous = (console->history_next + PLIB_CONSOLE_HISTORY_SIZE - 1) % PLIB_CONSOLE_HISTORY_SIZE;
    console->history_offset = 0;

    if (console->history_count > 0 && strcmp(console->history[previous], line) == 0)
    {
        return;
    }

    memmove(console->history[console->history_next], line, length + 1);

    console->history_next = (console->history_next + 1) % PLIB_CONSOLE_HISTORY_SIZE;

    if (console->history_count < PLIB_CONSOLE_HISTORY_SIZE)
    {
        ++console->history_count;
    }
}

bool plib_console_execute(plib_console_t *console, const char *line)
{
    size_t length = 0;

    while (length < PLIB_CONSOLE_LINE_SIZE && line[length] != '\0')
    {
        ++length;
    }

    if (length == PLIB_CONSOLE_LINE_SIZE)
    {
        plib_console_print(console, "Command line is too long.");
        return false;
    }

    const char *first = line;

    while (is_space(*first))
    {
        ++first;
    }

    if (*first == '\0')
    {
        return false;
    }

    char buffer[PLIB_CONSOLE_LINE_SIZE];
    char echo[PLIB_CONSOLE_LINE_SIZE + 2];
    memcpy(buffer, line, length + 1);
    memcpy(echo, "> ", 2);
    memcpy(echo + 2, buffer, length + 1);
    remember_line(console, buffer, length);
    plib_console_print(console, echo);

    const char *words[PLIB_CONSOLE_MAX_ARGS + 2];
    int count = 0;
    const char *error = parse_line(buffer, words, &count);

    if (error != NULL)
    {
        plib_console_print(console, error);
        return false;
    }

    const plib_console_command_t *command = find_command(console, words[0]);

    if (command == NULL)
    {
        plib_console_print(console, "Unknown command.");
        return false;
    }

    command->call(console, count - 1, words + 1, command->user);
    return true;
}

static void browse_history(plib_console_t *console, int direction)
{
    const int offset = console->history_offset + direction;

    if (offset < 0 || offset > console->history_count)
    {
        return;
    }

    if (console->history_offset == 0)
    {
        strcpy(console->draft, console->input);
    }

    console->history_offset = offset;
    const int slot = (console->history_next - offset + PLIB_CONSOLE_HISTORY_SIZE) % PLIB_CONSOLE_HISTORY_SIZE;

    strcpy(console->input, offset == 0 ? console->draft : console->history[slot]);
}

bool plib_console_update(plib_console_t *console)
{
    if (IsKeyPressed(KEY_GRAVE))
    {
        console->is_open = !console->is_open;

        while (GetCharPressed() != 0)
        {
            /* The toggle key may also have queued a text character. */
        }

        return true;
    }

    if (!console->is_open)
    {
        return false;
    }

    if (IsKeyPressed(KEY_UP) || IsKeyPressedRepeat(KEY_UP))
    {
        browse_history(console, 1);
    }

    if (IsKeyPressed(KEY_DOWN) || IsKeyPressedRepeat(KEY_DOWN))
    {
        browse_history(console, -1);
    }

    size_t length = strlen(console->input);

    if (length > 0 && (IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)))
    {
        do
        {
            --length;
        } while (length > 0 && utf8_continuation(console->input[length]));

        console->input[length] = '\0';
    }

    for (int codepoint = GetCharPressed(); codepoint != 0; codepoint = GetCharPressed())
    {
        if (codepoint >= 32 && codepoint != 127)
        {
            int bytes = 0;
            const char *text = CodepointToUTF8(codepoint, &bytes);

            if (length + (size_t)bytes < sizeof(console->input))
            {
                memcpy(console->input + length, text, (size_t)bytes);

                length += (size_t)bytes;
                console->input[length] = '\0';
            }
        }
    }

    if (IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER))
    {
        char line[PLIB_CONSOLE_LINE_SIZE];
        strcpy(line, console->input);

        console->input[0] = '\0';
        console->draft[0] = '\0';
        console->history_offset = 0;

        plib_console_execute(console, line);
    }

    return true;
}

void plib_console_draw(const plib_console_t *console)
{
    if (!console->is_open)
    {
        return;
    }

    const int font_size = 18;
    const int line_height = 22;
    const int margin = 8;
    const int width = GetScreenWidth();
    const int height = GetScreenHeight() / 2;
    const int prompt_width = MeasureText("> ", font_size);
    const int input_width = width - 2 * margin - prompt_width - 3;

    if (input_width <= 0 || height <= 2 * margin + font_size)
    {
        return;
    }

    DrawRectangle(0, 0, width, height, Fade(BLACK, 0.88f));

    const int input_y = height - margin - font_size;

    DrawText("> ", margin, input_y, font_size, SKYBLUE);

    const char *visible_input = console->input;

    while (*visible_input != '\0' && MeasureText(visible_input, font_size) > input_width)
    {
        do
        {
            ++visible_input;
        } while (utf8_continuation(*visible_input));
    }

    const int input_x = margin + prompt_width;

    DrawText(visible_input, input_x, input_y, font_size, RAYWHITE);

    const int caret_x = input_x + MeasureText(visible_input, font_size) + 1;

    DrawRectangle(caret_x, input_y, 2, font_size, SKYBLUE);

    BeginScissorMode(margin, 0, width - 2 * margin, input_y);

    int y = input_y - line_height;

    for (int line_index = 0; line_index < console->output_count && y >= margin; ++line_index, y -= line_height)
    {
        const int slot = (console->output_next - 1 - line_index + PLIB_CONSOLE_OUTPUT_SIZE) % PLIB_CONSOLE_OUTPUT_SIZE;

        DrawText(console->output[slot], margin, y, font_size, LIGHTGRAY);
    }

    EndScissorMode();
}
