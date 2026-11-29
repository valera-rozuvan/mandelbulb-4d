#include "image_view.hpp"

ImageView::ImageView(void)
{
  this->renderer = NULL;
  this->texture = NULL;
  this->width = 0;
  this->height = 0;
}

ImageView::~ImageView(void)
{
  this->clear();
}

void ImageView::setRenderer(SDL_Renderer* renderer_)
{
  this->renderer = renderer_;
}

void ImageView::clear(void)
{
  if (this->texture != NULL) {
    SDL_DestroyTexture(this->texture);
  }

  this->texture = NULL;
  this->width = 0;
  this->height = 0;
  this->path.clear();
}

bool ImageView::load(const std::string& path_)
{
  this->clear();
  this->error.clear();

  SDL_Surface* surface = SDL_LoadPNG(path_.c_str());
  if (surface == NULL) {
    this->error = "Could not read " + path_ + ": " + SDL_GetError();

    return false;
  }

  const int imageWidth = surface->w;
  const int imageHeight = surface->h;

  // Graphics cards limit the size of a texture. A larger image is scaled
  // down for display; the file on disk is not touched.
  const int maxSize = (int)SDL_GetNumberProperty(
    SDL_GetRendererProperties(this->renderer), SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER, 0
  );

  if (maxSize > 0 && (surface->w > maxSize || surface->h > maxSize)) {
    const double scaleX = (double)maxSize / (double)surface->w;
    const double scaleY = (double)maxSize / (double)surface->h;
    const double scale = scaleX < scaleY ? scaleX : scaleY;

    int scaledWidth = (int)(surface->w * scale);
    int scaledHeight = (int)(surface->h * scale);
    if (scaledWidth < 1) scaledWidth = 1;
    if (scaledHeight < 1) scaledHeight = 1;

    SDL_Surface* scaled = SDL_ScaleSurface(surface, scaledWidth, scaledHeight, SDL_SCALEMODE_LINEAR);
    SDL_DestroySurface(surface);
    surface = scaled;

    if (surface == NULL) {
      this->error = "Could not scale " + path_ + " for display: " + SDL_GetError();

      return false;
    }
  }

  this->texture = SDL_CreateTextureFromSurface(this->renderer, surface);
  SDL_DestroySurface(surface);

  if (this->texture == NULL) {
    this->error = "Could not display " + path_ + ": " + SDL_GetError();

    return false;
  }

  SDL_SetTextureScaleMode(this->texture, SDL_SCALEMODE_LINEAR);

  this->width = imageWidth;
  this->height = imageHeight;
  this->path = path_;

  return true;
}

bool ImageView::reload(void)
{
  if (this->path.empty()) {
    return false;
  }

  // A copy, because load() starts by clearing `path`.
  const std::string samePath = this->path;

  return this->load(samePath);
}
