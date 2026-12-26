/**
 * @file petelib_devtools_api.c
 * @brief The developer tools as a plugin (see petelib_devtools_api.h).
 */

#include "petelib_devtools.h"
#include "petelib_internal.h"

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

static const plib_devtools_api_t devtools_api = {
    .struct_size = sizeof(plib_devtools_api_t),
    .parse_arguments = parse_arguments,
    .save_png = save_png,
    .save_screenshot = save_screenshot,
};

PLIB_INTERNAL_DEFINE_PLUGIN(devtools, DEVTOOLS, devtools_api, NULL, 0)
