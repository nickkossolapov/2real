#include "sdl.h"

#include "render/texture_loader.h"

namespace engine {

InitError SdlContext::init(const SdlSettings& settings) {
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
    SDL_Log("SDL_Init Error: %s\n", SDL_GetError());
    return InitError::SDLInit;
  }

  SDL_Window* raw_window = nullptr;
  SDL_Renderer* raw_renderer = nullptr;

  if (!SDL_CreateWindowAndRenderer(settings.title,
                                   settings.width * settings.scale,
                                   settings.height * settings.scale,
                                   0,
                                   &raw_window,
                                   &raw_renderer)) {
    SDL_Log("Couldn't create window/renderer: %s", SDL_GetError());

    return InitError::WindowCreate;
  }

  window_.reset(raw_window);
  renderer_.reset(raw_renderer);

  if (const char* base_path = SDL_GetBasePath()) {
    if (auto icon = render::load_texture_file(std::string(base_path) + "resources/icon.png")) {
      auto* surface = SDL_CreateSurfaceFrom(icon->width,
                                            icon->height,
                                            SDL_PIXELFORMAT_ARGB8888,
                                            icon->data.data(),
                                            icon->width * sizeof(uint32_t));
      if (surface != nullptr) {
        if (!SDL_SetWindowIcon(window_.get(), surface)) {
          SDL_Log("Warning: Could not set window icon: %s", SDL_GetError());
        }
        SDL_DestroySurface(surface);
      } else {
        SDL_Log("Warning: Could not create icon surface: %s", SDL_GetError());
      }
    } else {
      SDL_Log("Warning: Could not load window icon");
    }
  } else {
    SDL_Log("Warning: Could not locate window icon: %s", SDL_GetError());
  }

  if (settings.enable_v_sync) {
    if (!SDL_SetRenderVSync(renderer_.get(), 1)) {
      SDL_Log("Could not enable VSync! SDL error: %s\n", SDL_GetError());

      return InitError::VSyncEnable;
    }
  }

  auto* texture = SDL_CreateTexture(renderer_.get(),
                                    SDL_PIXELFORMAT_ARGB8888,
                                    SDL_TEXTUREACCESS_STREAMING,
                                    settings.width,
                                    settings.height);

  if (texture == nullptr) {
    SDL_Log("Couldn't create texture: %s", SDL_GetError());

    return InitError::DisplayTextureCreate;
  }

  SDL_SetTextureScaleMode(texture, settings.scale_mode);

  display_texture_.reset(texture);

  if (int count = 0; SDL_JoystickID* ids = SDL_GetGamepads(&count)) {
    if (count > 0) {
      auto* gamepad = SDL_OpenGamepad(ids[0]);

      if (gamepad == nullptr) {
        SDL_Log("Warning: Unable to open game controller! SDL Error: %s\n", SDL_GetError());
      }

      controller_.reset(gamepad);
    } else {
      SDL_Log("Warning: No gamepads connected!\n");
    }
    SDL_free(ids);
  }

  return InitError::None;
}

SdlContext::~SdlContext() {
  controller_.reset();
  display_texture_.reset();
  renderer_.reset();
  window_.reset();
  SDL_Quit();
}

} // namespace engine
