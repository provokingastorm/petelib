/**
 * @file petelib_devtools_api.c
 * @brief The developer tools as a plugin (see petelib_devtools_api.h).
 */

#include <stdio.h>

#include "petelib_devtools.h"
#include "petelib_internal.h"

#define DEFAULT_WIDTH 320
#define DEFAULT_FONT_SIZE 10
#define TEXT_SIZE 96
#define MAX_ROWS 512 /**< a node under several parents has several rows */
#define JUST_ENDED_SECONDS 0.5f
#define FRAME_MILLISECONDS (1000.0f / 60.0f)

/** @brief Was the last `--capture` folder too long for the buffer? */
static bool is_folder_cut(const int32_t argument_count, char *const *const arguments, const size_t folder_size)
{
    bool is_cut = false;

    for (int32_t index = 1; index + 1 < argument_count; ++index)
    {
        if (strcmp(arguments[index], "--capture") == 0)
        {
            is_cut = strlen(arguments[index + 1]) >= folder_size;
        }
    }

    return is_cut;
}

static plib_result_t parse_arguments(const int32_t argument_count, char *const *const arguments, const char *const target_option, char *const out_folder, const size_t folder_size, plib_devtools_args_t *const out_arguments)
{
    if (arguments == NULL || out_folder == NULL || folder_size == 0 || out_arguments == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    plib_devtools_parse_args(argument_count, arguments, target_option, out_folder, folder_size, out_arguments);

    if (out_arguments->mode == PLIB_DEVTOOLS_MODE_CAPTURE && is_folder_cut(argument_count, arguments, folder_size))
    {
        out_folder[0] = '\0';
        return PLIB_ERROR_CAPACITY;
    }

    return PLIB_OK;
}

static plib_result_t save_image(const Image image, const char *const folder, const char *const name)
{
    if (image.data == NULL)
    {
        return PLIB_ERROR_OUT_OF_MEMORY;
    }

    return plib_devtools_save_png(image, folder, name, false) ? PLIB_OK : PLIB_ERROR_PLATFORM;
}

static bool is_text(const char *const text)
{
    return text != NULL && text[0] != '\0';
}

static plib_result_t save_png(const unsigned char *const rgba, const int32_t width, const int32_t height, const char *const folder, const char *const name)
{
    if (rgba == NULL || width <= 0 || height <= 0 || !is_text(folder) || !is_text(name))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const Image view = { (void *)rgba, width, height, 1, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8 };

    return save_image(ImageCopy(view), folder, name);
}

static plib_result_t save_screenshot(const char *const folder, const char *const name)
{
    if (!is_text(folder) || !is_text(name))
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    return IsWindowReady() ? save_image(LoadImageFromScreen(), folder, name) : PLIB_ERROR_WOULD_BLOCK;
}

/* ========================================================================== */
/* Panels                                                                     */
/* ========================================================================== */

static const Color background_color = { 12, 14, 20, 215 };
static const Color title_color = { 150, 200, 255, 255 };
static const Color active_color = { 110, 235, 120, 255 };
static const Color ended_color = { 240, 215, 100, 255 };
static const Color ready_color = { 225, 225, 225, 255 };
static const Color blocked_color = { 125, 125, 135, 255 };
static const Color bar_color = { 60, 110, 190, 160 };
static const Color slow_color = { 200, 80, 60, 160 };

/** @brief A panel with its defaults filled in. */
typedef struct frame_s
{
    int x;
    int y;
    int width;
    int font_size;
    int line_height;
    int margin;
    int line_count; /**< that fit, the title included */
} frame_t;

static plib_result_t open_frame(const plib_devtools_panel_t *const panel, frame_t *const out_frame)
{
    if (panel == NULL || panel->struct_size < sizeof(*panel) || panel->width < 0 || panel->height < 0 || panel->font_size < 0)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    if (!IsWindowReady())
    {
        return PLIB_ERROR_WOULD_BLOCK;
    }

    const int height = (panel->height > 0) ? panel->height : GetScreenHeight() - panel->y;

    out_frame->x = panel->x;
    out_frame->y = panel->y;
    out_frame->width = (panel->width > 0) ? panel->width : DEFAULT_WIDTH;
    out_frame->font_size = (panel->font_size > 0) ? panel->font_size : DEFAULT_FONT_SIZE;
    out_frame->line_height = out_frame->font_size + out_frame->font_size / 2;
    out_frame->margin = out_frame->font_size / 2;
    out_frame->line_count = (height - 2 * out_frame->margin) / out_frame->line_height;
    return PLIB_OK;
}

static void draw_background(const frame_t *const frame, const int line_count)
{
    DrawRectangle(frame->x, frame->y, frame->width, line_count * frame->line_height + 2 * frame->margin, background_color);
}

/** @brief Cuts a text to a width in pixels. */
static void fit_text(char *const text, const int font_size, const int width)
{
    size_t length = strlen(text);

    while (length > 0 && MeasureText(text, font_size) > width)
    {
        length -= 1;
        text[length] = '\0';
    }
}

/** @brief Draws one line: a text on the left, cut where the one on the right begins. */
static void draw_line(const frame_t *const frame, const int line, const int indent, char *const text, const char *const right_text, const Color color)
{
    const int y = frame->y + frame->margin + line * frame->line_height;
    const int left = frame->x + frame->margin + indent;
    const int right = frame->x + frame->width - frame->margin - MeasureText(right_text, frame->font_size);

    fit_text(text, frame->font_size, right - frame->margin - left);
    DrawText(text, left, y, frame->font_size, color);
    DrawText(right_text, right, y, frame->font_size, color);
}

/* ========================================================================== */
/* The behavior tree                                                          */
/* ========================================================================== */

typedef struct tree_row_s
{
    int32_t node;
    int32_t depth;
} tree_row_t;

typedef struct tree_rows_s
{
    const plib_behavior_graph_t *tree;
    int32_t count;
    tree_row_t rows[MAX_ROWS];
} tree_rows_t;

/** @brief Lists a node and everything below it.  The depth limit also ends a circle. */
static void add_rows(tree_rows_t *const list, const int32_t node, const int32_t depth)
{
    plib_behavior_node_info_t info = { .struct_size = sizeof(info) };

    if (list->count >= MAX_ROWS || depth >= PLIB_BEHAVIOR_MAX_DEPTH || plib_behavior_get_api()->tree_get_node(list->tree, node, &info) != PLIB_OK)
    {
        return;
    }

    list->rows[list->count] = (tree_row_t){ node, depth };
    list->count += 1;

    for (int32_t index = 0; index < info.child_count; ++index)
    {
        add_rows(list, info.children[index], depth + 1);
    }
}

static const char *get_type_text(const plib_behavior_node_type_t type)
{
    switch (type)
    {
        case PLIB_BEHAVIOR_NODE_ACTION:
            return "action";

        case PLIB_BEHAVIOR_NODE_PRIORITY:
            return "priority";

        case PLIB_BEHAVIOR_NODE_SEQUENCE:
            return "sequence";

        case PLIB_BEHAVIOR_NODE_SEQUENCE_LOOP:
            return "loop";

        case PLIB_BEHAVIOR_NODE_RANDOM:
            return "random";

        case PLIB_BEHAVIOR_NODE_ONE_OFF_RANDOM:
            return "random, once each";

        case PLIB_BEHAVIOR_NODE_IMPULSE:
            return "impulse";
    }

    return "?";
}

static void format_node(const plib_behavior_graph_t *const tree, const int32_t node, char *const out_text)
{
    const plib_behavior_api_t *const behavior = plib_behavior_get_api();
    plib_behavior_node_info_t info = { .struct_size = sizeof(info) };

    behavior->tree_get_node(tree, node, &info);

    const bool has_name = strcmp(info.name, "?") != 0;

    if (info.type == PLIB_BEHAVIOR_NODE_IMPULSE)
    {
        snprintf(out_text, TEXT_SIZE, "%s -> %s", has_name ? info.name : "impulse", behavior->tree_get_node_name(tree, info.target));
    }
    else if (info.type == PLIB_BEHAVIOR_NODE_ACTION)
    {
        snprintf(out_text, TEXT_SIZE, "%s", has_name ? info.name : "action");
    }
    else if (has_name)
    {
        snprintf(out_text, TEXT_SIZE, "%s (%s)", info.name, get_type_text(info.type));
    }
    else
    {
        snprintf(out_text, TEXT_SIZE, "(%s)", get_type_text(info.type));
    }
}

/** @brief Says what a node is doing, or why it can't start.  @return Its color. */
static Color describe_state(const plib_behavior_node_view_t *const view, char *const out_text)
{
    out_text[0] = '\0';

    if (view->is_active)
    {
        snprintf(out_text, TEXT_SIZE, "%.1f s", (double)view->run_seconds);
        return active_color;
    }

    if (!view->is_enabled)
    {
        snprintf(out_text, TEXT_SIZE, "off in this style");
    }
    else if (!view->has_tags)
    {
        snprintf(out_text, TEXT_SIZE, "other tags");
    }
    else if (!view->has_stimulus)
    {
        snprintf(out_text, TEXT_SIZE, "no stimulus");
    }
    else if (view->cooldown_seconds_left > 0.0f)
    {
        snprintf(out_text, TEXT_SIZE, "wait %.1f s", (double)view->cooldown_seconds_left);
    }

    if (view->has_run && view->seconds_since_run < JUST_ENDED_SECONDS)
    {
        return ended_color;
    }

    return (out_text[0] != '\0') ? blocked_color : ready_color;
}

/** @brief What a row shows.  An impulse that could start still depends on its target. */
static void get_row_view(const plib_behavior_agent_t *const actor, const plib_behavior_graph_t *const tree, const int32_t node, plib_behavior_node_view_t *const out_view)
{
    const plib_behavior_api_t *const behavior = plib_behavior_get_api();
    plib_behavior_node_info_t info = { .struct_size = sizeof(info) };

    behavior->tree_get_node(tree, node, &info);
    behavior->actor_get_node_view(actor, node, out_view);

    const bool can_start = out_view->is_enabled && out_view->has_tags && out_view->has_stimulus && out_view->cooldown_seconds_left <= 0.0f;

    if (info.type == PLIB_BEHAVIOR_NODE_IMPULSE && !out_view->is_active && can_start)
    {
        plib_behavior_node_view_t target = { .struct_size = sizeof(target) };

        behavior->actor_get_node_view(actor, info.target, &target);

        out_view->is_enabled = target.is_enabled;
        out_view->has_tags = target.has_tags;
        out_view->has_stimulus = target.has_stimulus;
        out_view->cooldown_seconds_left = target.cooldown_seconds_left;
    }
}

/** @brief The first row to show, so that the last active one is in view. */
static int32_t find_first_row(const plib_behavior_agent_t *const actor, const tree_rows_t *const list, const int32_t visible)
{
    int32_t last_active = 0;

    for (int32_t index = 0; index < list->count; ++index)
    {
        if (plib_behavior_get_api()->actor_is_node_active(actor, list->rows[index].node))
        {
            last_active = index;
        }
    }

    const int32_t wanted = last_active - visible / 2;
    const int32_t last_first = list->count - visible;
    const int32_t first = (wanted < last_first) ? wanted : last_first;

    return (first > 0) ? first : 0;
}

static plib_result_t draw_behavior(const plib_behavior_agent_t *const actor, const plib_devtools_panel_t *const panel)
{
    const plib_behavior_api_t *const behavior = plib_behavior_get_api();
    char text[TEXT_SIZE];
    char state_text[TEXT_SIZE];
    tree_rows_t list;
    frame_t frame;

    if (actor == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const plib_result_t result = open_frame(panel, &frame);

    if (result != PLIB_OK || frame.line_count < 2)
    {
        return result;
    }

    list.tree = behavior->actor_get_tree(actor);
    list.count = 0;
    add_rows(&list, behavior->tree_get_root(list.tree), 0);

    const int32_t room = frame.line_count - 1;
    const int32_t visible = (list.count < room) ? list.count : room;
    const int32_t first = find_first_row(actor, &list, visible);

    draw_background(&frame, visible + 1);
    snprintf(text, sizeof(text), "%s", (panel->title != NULL) ? panel->title : "Behavior");

    if (visible < list.count)
    {
        snprintf(state_text, sizeof(state_text), "%d-%d of %d", (int)first + 1, (int)(first + visible), (int)list.count);
    }
    else
    {
        state_text[0] = '\0';
    }

    draw_line(&frame, 0, 0, text, state_text, title_color);

    for (int32_t line = 0; line < visible; ++line)
    {
        const tree_row_t *const row = &list.rows[first + line];
        plib_behavior_node_view_t view = { .struct_size = sizeof(view) };

        get_row_view(actor, list.tree, row->node, &view);
        format_node(list.tree, row->node, text);

        const Color color = describe_state(&view, state_text);

        draw_line(&frame, line + 1, row->depth * frame.font_size, text, state_text, color);
    }

    return PLIB_OK;
}

/* ========================================================================== */
/* The profile                                                                */
/* ========================================================================== */

/** @brief Draws one name's bar.  The full width is a frame at 60 per second. */
static void draw_bar(const frame_t *const frame, const int line, const float milliseconds)
{
    const float share = milliseconds / FRAME_MILLISECONDS;
    const int room = frame->width - 2 * frame->margin;
    const int width = (share < 1.0f) ? (int)(share * (float)room) : room;

    DrawRectangle(frame->x + frame->margin, frame->y + frame->margin + line * frame->line_height, width, frame->font_size, (share < 1.0f) ? bar_color : slow_color);
}

static plib_result_t draw_profile(const plib_profiler_t *const profiler, const plib_devtools_panel_t *const panel)
{
    const plib_profiler_api_t *const api = plib_profiler_get_api();
    char text[TEXT_SIZE];
    char numbers[TEXT_SIZE];
    frame_t frame;

    if (profiler == NULL)
    {
        return PLIB_ERROR_INVALID_ARGUMENT;
    }

    const plib_result_t result = open_frame(panel, &frame);

    if (result != PLIB_OK || frame.line_count < 2)
    {
        return result;
    }

    const int32_t zone_count = api->get_zone_count(profiler);
    const int32_t visible = (zone_count < frame.line_count - 1) ? zone_count : frame.line_count - 1;

    draw_background(&frame, visible + 1);
    snprintf(text, sizeof(text), "%s", (panel->title != NULL) ? panel->title : "Profile");
    draw_line(&frame, 0, 0, text, "average / peak ms", title_color);

    for (int32_t line = 0; line < visible; ++line)
    {
        plib_profiler_zone_t zone = { .struct_size = sizeof(zone) };

        api->get_zone(profiler, line, &zone);
        draw_bar(&frame, line + 1, zone.average_milliseconds);
        snprintf(text, sizeof(text), "%s", zone.name);

        if (zone.call_count > 1)
        {
            snprintf(text, sizeof(text), "%s x%d", zone.name, (int)zone.call_count);
        }

        snprintf(numbers, sizeof(numbers), "%.2f / %.2f", (double)zone.average_milliseconds, (double)zone.peak_milliseconds);
        draw_line(&frame, line + 1, zone.depth * frame.font_size, text, numbers, ready_color);
    }

    return PLIB_OK;
}

static const plib_devtools_api_t devtools_api = {
    .struct_size = sizeof(plib_devtools_api_t),
    .parse_arguments = parse_arguments,
    .save_png = save_png,
    .save_screenshot = save_screenshot,
    .draw_behavior = draw_behavior,
    .draw_profile = draw_profile,
};

PLIB_INTERNAL_DEFINE_PLUGIN(devtools, DEVTOOLS, devtools_api, NULL, 0)
