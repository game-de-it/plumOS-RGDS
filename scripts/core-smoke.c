#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <libretro.h>

static unsigned frames;

static bool environment(unsigned command, void *data)
{
    switch (command) {
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT:
    case RETRO_ENVIRONMENT_SET_SUPPORT_NO_GAME:
        return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE:
        *(bool *)data = true;
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE:
        *(bool *)data = false;
        return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY:
        *(const char **)data = "/tmp";
        return true;
    default:
        return false;
    }
}

static void video(const void *pixels, unsigned width, unsigned height, size_t pitch)
{
    if (pixels && width && height && pitch)
        ++frames;
}

static void audio(int16_t left, int16_t right) { (void)left; (void)right; }
static size_t audio_batch(const int16_t *samples, size_t count) { (void)samples; return count; }
static void poll_input(void) {}
static int16_t input(unsigned port, unsigned device, unsigned index, unsigned id)
{
    (void)port; (void)device; (void)index; (void)id;
    return 0;
}

#define LOAD(name, return_type, args) \
    return_type (*name) args = dlsym(core, #name); \
    if (!name) { fprintf(stderr, "%s\n", dlerror()); return 1; }

int main(int argc, char **argv)
{
    if (argc < 2 || argc > 3)
        return 2;
    void *core = dlopen(argv[1], RTLD_NOW);
    if (!core) {
        fprintf(stderr, "%s\n", dlerror());
        return 1;
    }

    LOAD(retro_set_environment, void, (retro_environment_t))
    LOAD(retro_set_video_refresh, void, (retro_video_refresh_t))
    LOAD(retro_set_audio_sample, void, (retro_audio_sample_t))
    LOAD(retro_set_audio_sample_batch, void, (retro_audio_sample_batch_t))
    LOAD(retro_set_input_poll, void, (retro_input_poll_t))
    LOAD(retro_set_input_state, void, (retro_input_state_t))
    LOAD(retro_get_system_info, void, (struct retro_system_info *))
    LOAD(retro_init, void, (void))
    LOAD(retro_load_game, bool, (const struct retro_game_info *))
    LOAD(retro_run, void, (void))
    LOAD(retro_unload_game, void, (void))
    LOAD(retro_deinit, void, (void))

    retro_set_environment(environment);
    retro_set_video_refresh(video);
    retro_set_audio_sample(audio);
    retro_set_audio_sample_batch(audio_batch);
    retro_set_input_poll(poll_input);
    retro_set_input_state(input);
    retro_init();
    struct retro_system_info info = {0};
    retro_get_system_info(&info);
    struct retro_game_info game = {0};
    if (argc == 3) {
        game.path = argv[2];
        if (!info.need_fullpath) {
            FILE *file = fopen(game.path, "rb");
            if (!file)
                return 1;
            fseek(file, 0, SEEK_END);
            game.size = ftell(file);
            rewind(file);
            void *buffer = malloc(game.size);
            if (!buffer || fread(buffer, 1, game.size, file) != game.size)
                return 1;
            game.data = buffer;
            fclose(file);
        }
    }
    if (!retro_load_game(argc == 3 ? &game : NULL))
        return 1;
    for (unsigned iteration = 0; iteration < 120; ++iteration)
        retro_run();
    retro_unload_game();
    retro_deinit();
    free((void *)game.data);
    printf("%s %s: %u rendered frames\n", info.library_name, info.library_version, frames);
    dlclose(core);
    return frames > 0 ? 0 : 1;
}
