#include <godot_cpp/classes/rd_texture_format.hpp>
#include <godot_cpp/classes/rd_texture_view.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/texture2drd.hpp>
#include <godot_cpp/godot.hpp>
#include <rive/animation/linear_animation_instance.hpp>
#include <rive/animation/state_machine_input_instance.hpp>
#include <rive/animation/state_machine_instance.hpp>
#include <rive/assets/audio_asset.hpp>
#include <rive/assets/font_asset.hpp>
#include <rive/assets/image_asset.hpp>
#include <rive/audio_event.hpp>
#include <rive/bindable_artboard.hpp>
#include <rive/file_asset_loader.hpp>
#include <rive/text/text_value_run.hpp>
#include <rive/viewmodel/viewmodel.hpp>
#include <rive/custom_property_boolean.hpp>
#include <rive/custom_property_color.hpp>
#include <rive/custom_property_number.hpp>
#include <rive/custom_property_string.hpp>
#include <rive/event.hpp>
#include <rive/event_report.hpp>
#include <rive/input/focusable.hpp>
#include <rive/scroll_event.hpp>
#include <rive/viewmodel/runtime/viewmodel_instance_runtime.hpp>
#include <rive/file.hpp>
#include <rive/renderer/render_context.hpp>
#include <rive/renderer/rive_renderer.hpp>
#include <rive/shapes/paint/shape_paint.hpp>
#include <cmath>
#ifdef RIVE_METAL
#import <Metal/Metal.h>
#include <mach/mach.h>
#include <rive/renderer/metal/render_context_metal_impl.h>
using Target = rive::gpu::RenderTargetMetal;
#else
#include <rive/renderer/vulkan/render_context_vulkan_impl.hpp>
#include <rive/renderer/vulkan/render_target_vulkan.hpp>
using Target = rive::gpu::RenderTargetVulkanImpl;
// Supplied by the patched Android template. Never submit outside Godot's queue lock.
extern "C" int32_t rive_godot_vk_submit_v2(uint64_t queue, uint64_t command, uint64_t fence,
                                           uint64_t atlas);
#endif

using namespace godot;
using namespace rive::gpu;
using RD = RenderingDevice;

namespace {
// ARM64 allocation sizes observed in both pinned Unity binaries. A feature
// macro can change object layout without changing the exported method names.
static_assert(sizeof(rive::ArtboardInstance) == 1184);
static_assert(sizeof(rive::StateMachineInstance) == 352);
static_assert(sizeof(rive::ViewModelInstanceRuntime) == 96);
static_assert(sizeof(rive::RiveRenderer) == 96);

#ifdef ATLAS_SHA256
Vector2i live; // Render thread only: sessions and owned contexts.
#endif

struct Actor {
  std::unique_ptr<rive::ArtboardInstance> board;
  rive::rcp<rive::ViewModelInstanceRuntime> model;
  std::unique_ptr<rive::StateMachineInstance> machine;
  rive::rcp<rive::RenderPath> clip;
  Rect2 region;
  PackedStringArray watched;

  rive::Fit fit = rive::Fit::contain;
  rive::Alignment alignment;
  float scale = 1;
  void resize() {
    if (fit == rive::Fit::layout && region.has_area()) {
      board->width(region.size.x / scale);
      board->height(region.size.y / scale);
    }
  }
  rive::Mat2D transform() const {
    auto p = region.position, end = region.get_end();
    return rive::computeAlignment(fit, alignment, {p.x, p.y, end.x, end.y}, board->bounds(), scale);
  }
  rive::Vec2D point(Vector2 p) const {
    p += region.position;
    return transform().invertOrIdentity() * rive::Vec2D(p.x, p.y);
  }
};

Color from_argb(uint32_t c) { return Color::hex((c << 8) | (c >> 24)); }

Dictionary event_properties(rive::Event *event) {
  Dictionary values;
  for (auto child : event->children()) {
    auto key = String::utf8(child->name().c_str());
    if (child->is<rive::CustomPropertyNumber>())
      values[key] = child->as<rive::CustomPropertyNumber>()->propertyValue();
    else if (child->is<rive::CustomPropertyBoolean>())
      values[key] = child->as<rive::CustomPropertyBoolean>()->propertyValue();
    else if (child->is<rive::CustomPropertyString>())
      values[key] = String::utf8(child->as<rive::CustomPropertyString>()->propertyValue().c_str());
    else if (child->is<rive::CustomPropertyColor>())
      values[key] = from_argb(child->as<rive::CustomPropertyColor>()->propertyValue());
  }
  return values;
}

// Resolve only media. The runtime remains responsible for embedded scripts.
struct MediaLoader : rive::FileAssetLoader {
  Dictionary assets;
  bool failed = false;
  bool loadContents(rive::FileAsset &asset, rive::Span<const uint8_t> embedded,
                    rive::Factory *factory) override {
    if (!asset.is<rive::ImageAsset>() && !asset.is<rive::FontAsset>() &&
        !asset.is<rive::AudioAsset>())
      return false;
    Variant data = assets.get(int64_t(asset.assetId()), Variant());
    if (data.get_type() == Variant::NIL)
      data = assets.get(String::utf8(asset.uniqueFilename().c_str()), Variant());
    if (data.get_type() == Variant::NIL && embedded.size())
      return false;
    if (data.get_type() != Variant::PACKED_BYTE_ARRAY) {
      failed = true;
      return true;
    }
    PackedByteArray bytes = data;
    if (bytes.is_empty()) {
      failed = true;
      return true;
    }
    rive::SimpleArray<uint8_t> copy(bytes.ptr(), bytes.size());
    if (!asset.decode(copy, factory))
      failed = true;
    return true;
  }
};

struct Surface {
  RID rid;
  rive::rcp<Target> target;
  ~Surface() {
    target = nullptr;
    if (rid.is_valid())
      RenderingServer::get_singleton()->get_rendering_device()->free_rid(rid);
  }
};

// A File retains its factory by raw pointer. All targets using it must also
// share the frame numbers and completion fences used by that factory.
struct Backend {
  RD *rd = RenderingServer::get_singleton()->get_rendering_device();
  std::unique_ptr<RenderContext> ctx;
  rive::rcp<rive::File> file;
  std::vector<std::unique_ptr<Surface>> idle;
  int limit = 0, leased = 0;
  bool fixed = false;
  bool failed = false;
  static constexpr int slots = 3;
  uint64_t serial = 0;
#ifdef RIVE_METAL
  id<MTLCommandQueue> queue;
  id<MTLCommandBuffer> pending[slots] = {};
#else
  VkDevice device{};
  VkQueue queue{};
  VkCommandPool pool{};
  VkCommandBuffer buffers[slots]{};
  VkFence fences[slots]{};
#endif

  void drain() {
#ifdef RIVE_METAL
    for (auto cmd : pending)
      [cmd waitUntilCompleted];
#else
    if (serial && rive_godot_vk_submit_v2(uint64_t(queue), 0, 0, 0)) {
      failed = true;
      ERR_PRINT("RiveAtlas: Vulkan queue wait failed during close");
    }
#endif
  }
  ~Backend() {
#ifndef RIVE_METAL
    if (pool) {
      for (auto f : fences)
        if (f)
          vkDestroyFence(device, f, nullptr);
      vkDestroyCommandPool(device, pool, nullptr);
    }
#endif
    idle.clear();
    file = nullptr;
    if (ctx) {
      ctx.reset();
#ifdef ATLAS_SHA256
      --live.y;
#endif
    }
  }

  uint64_t get(RD::DriverResource r, RID id = RID()) const {
    return rd->get_driver_resource(r, id, 0);
  }
  bool allocate(Surface &surface, int width, int height) {
    auto &rid = surface.rid;
    auto &target = surface.target;
#ifdef RIVE_METAL
    // Godot 4.8's default Metal heaps are untracked. Its render graph cannot
    // insert fences for Rive's external encoder, so import a tracked texture.
    auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                   width:width
                                                                  height:height
                                                               mipmapped:NO];
    desc.storageMode = MTLStorageModePrivate;
    desc.hazardTrackingMode = MTLHazardTrackingModeTracked;
    desc.usage =
        MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget | MTLTextureUsagePixelFormatView;
    auto t = [queue.device newTextureWithDescriptor:desc];
    if (!t || t.hazardTrackingMode != MTLHazardTrackingModeTracked)
      return false;
    rid = rd->texture_create_from_extension(
        RD::TEXTURE_TYPE_2D, RD::DATA_FORMAT_R8G8B8A8_UNORM, RD::TEXTURE_SAMPLES_1,
        RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT,
        uint64_t((__bridge void *)t), width, height, 1, 1);
#else
    Ref<RDTextureFormat> fmt;
    Ref<RDTextureView> view;
    fmt.instantiate();
    view.instantiate();
    fmt->set_width(width);
    fmt->set_height(height);
    fmt->set_format(RD::DATA_FORMAT_R8G8B8A8_UNORM);
    // Texture2DRD also creates an sRGB view. Vulkan needs mutable format at creation.
    fmt->add_shareable_format(RD::DATA_FORMAT_R8G8B8A8_UNORM);
    fmt->add_shareable_format(RD::DATA_FORMAT_R8G8B8A8_SRGB);
    fmt->set_usage_bits(RD::TEXTURE_USAGE_COLOR_ATTACHMENT_BIT | RD::TEXTURE_USAGE_SAMPLING_BIT |
                        RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT | RD::TEXTURE_USAGE_CAN_COPY_TO_BIT |
                        RD::TEXTURE_USAGE_INPUT_ATTACHMENT_BIT);
    rid = rd->texture_create(fmt, view);
#endif
    if (!rid.is_valid())
      return false;
#ifdef RIVE_METAL
    target = ctx->static_impl_cast<RenderContextMetalImpl>()->makeRenderTarget(t.pixelFormat, width,
                                                                               height);
    if (!target)
      return false;
    target->setTargetTexture(t);
#else
    auto image = (VkImage)get(RD::DRIVER_RESOURCE_TEXTURE, rid);
    auto imageView = (VkImageView)get(RD::DRIVER_RESOURCE_TEXTURE_VIEW, rid);
    if (!image || !imageView)
      return false;
    auto usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT |
                 VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT |
                 VK_IMAGE_USAGE_INPUT_ATTACHMENT_BIT;
    target = ctx->static_impl_cast<RenderContextVulkanImpl>()->makeRenderTarget(
        width, height, VK_FORMAT_R8G8B8A8_UNORM, usage);
    if (!target)
      return false;
    target->setTargetImageView(imageView, image, {});
#endif
    return true;
  }

  bool initialize() {
    if (!rd)
      return false;
    auto driver = RenderingServer::get_singleton()->get_current_rendering_driver_name();
#ifdef RIVE_METAL
    if (driver != "metal")
      return false;
    queue = (__bridge id<MTLCommandQueue>)(void *)get(RD::DRIVER_RESOURCE_COMMAND_QUEUE);
    if (!queue)
      return false;
#ifdef ATLAS_SHA256
    static dispatch_once_t once;
    dispatch_once(&once, ^{
      fprintf(stderr, "RiveAtlas Metal queue: %s\n", NSStringFromClass([queue class]).UTF8String);
    });
#endif
    ctx = RenderContextMetalImpl::MakeContext(queue.device);
#else
    if (driver != "vulkan")
      return false;
    auto instance = (VkInstance)get(RD::DRIVER_RESOURCE_TOPMOST_OBJECT);
    auto gpu = (VkPhysicalDevice)get(RD::DRIVER_RESOURCE_PHYSICAL_DEVICE);
    device = (VkDevice)get(RD::DRIVER_RESOURCE_LOGICAL_DEVICE);
    queue = (VkQueue)get(RD::DRIVER_RESOURCE_COMMAND_QUEUE);
    if (!instance || !gpu || !device || !queue)
      return false;
    VkCommandPoolCreateInfo pc{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pc.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pc.queueFamilyIndex = get(RD::DRIVER_RESOURCE_QUEUE_FAMILY);
    if (vkCreateCommandPool(device, &pc, nullptr, &pool))
      return false;
    VkCommandBufferAllocateInfo ca{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ca.commandPool = pool;
    ca.commandBufferCount = slots;
    if (vkAllocateCommandBuffers(device, &ca, buffers))
      return false;
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    for (auto &f : fences)
      if (vkCreateFence(device, &fi, nullptr, &f))
        return false;
    VkPhysicalDeviceFeatures feat;
    vkGetPhysicalDeviceFeatures(gpu, &feat);
    VulkanFeatures f{};
    f.fragmentStoresAndAtomics = feat.fragmentStoresAndAtomics;
    f.independentBlend = feat.independentBlend;
    f.shaderStorageImageExtendedFormats = feat.shaderStorageImageExtendedFormats;
    f.shaderClipDistance = feat.shaderClipDistance;
    ctx = RenderContextVulkanImpl::MakeContext(instance, gpu, device, f, vkGetInstanceProcAddr);
#endif
    if (!ctx)
      return false;
#ifdef ATLAS_SHA256
    ++live.y;
#endif
    return true;
  }

  bool draw(Surface &surface, std::vector<Actor> &actors);

  std::unique_ptr<Surface> take(int w, int h, bool replacing) {
    if (failed || (fixed && !replacing && leased >= limit))
      return {};
    for (auto it = idle.begin(); it != idle.end(); ++it) {
      if ((*it)->target->width() != w || (*it)->target->height() != h)
        continue;
      auto result = std::move(*it);
      idle.erase(it);
      // Clear previous content before publishing the RID to a different view.
      std::vector<Actor> empty;
      if (!draw(*result, empty)) {
        failed = true;
        drain();
        return {};
      }
      ++leased;
      return result;
    }
    if (fixed && !idle.empty() && leased + int(idle.size()) >= limit)
      idle.pop_back();
    auto result = std::make_unique<Surface>();
    if (!allocate(*result, w, h))
      return {};
    ++leased;
    return result;
  }
  void release(std::unique_ptr<Surface> surface) {
    --leased;
    if (!failed && int(idle.size()) < limit && (!fixed || leased + int(idle.size()) < limit))
      idle.push_back(std::move(surface));
  }
};
} // namespace

class RiveFile : public RefCounted {
  GDCLASS(RiveFile, RefCounted)
  String key;
  // Object IDs do not retain files. Remove expired entries at the next lookup.
  inline static std::vector<uint64_t> active;
#ifdef ATLAS_SHA256
  inline static int64_t imports = 0;
  static int64_t import_count() { return imports; }
#endif
protected:
  static void _bind_methods() {
    ClassDB::bind_static_method("RiveFile", D_METHOD("acquire", "bytes", "cache_id", "assets"),
                                &RiveFile::acquire, DEFVAL(String()), DEFVAL(Dictionary()));
    ClassDB::bind_method(D_METHOD("configure_pool", "capacity", "fixed"), &RiveFile::configure_pool,
                         DEFVAL(false));
    ClassDB::bind_method(D_METHOD("pool_counts"), &RiveFile::pool_counts);
#ifdef ATLAS_SHA256
    ClassDB::bind_static_method("RiveFile", D_METHOD("import_count"), &RiveFile::import_count);
#endif
  }

public:
  std::unique_ptr<Backend> gpu;
  bool configure_pool(int capacity, bool fixed) {
    if (!RenderingServer::get_singleton()->is_on_render_thread() || !gpu || capacity < 0 ||
        capacity > 16 || (fixed && (capacity == 0 || gpu->leased > capacity)))
      return false;
    gpu->fixed = fixed;
    gpu->limit = capacity;
    while (int(gpu->idle.size()) > capacity - (fixed ? gpu->leased : 0))
      gpu->idle.pop_back();
    return true;
  }
  Vector2i pool_counts() const {
    if (!RenderingServer::get_singleton()->is_on_render_thread() || !gpu)
      return {};
    return Vector2i(gpu->leased, gpu->idle.size());
  }
  ~RiveFile() {
    auto rs = RenderingServer::get_singleton();
    if (gpu && (!rs || !rs->is_on_render_thread())) {
      gpu.release();
      ERR_PRINT("RiveFile: drop the last reference on the render thread");
    }
  }
  static Ref<RiveFile> acquire(const PackedByteArray &bytes, const String &key = {},
                               const Dictionary &assets = {}) {
    auto rs = RenderingServer::get_singleton();
    if (!rs->is_on_render_thread() || bytes.is_empty())
      return {};
    if (!key.is_empty()) {
      for (auto it = active.begin(); it != active.end();) {
        auto file = Object::cast_to<RiveFile>(ObjectDB::get_instance(*it));
        if (!file || file->gpu->failed || file->gpu->rd != rs->get_rendering_device()) {
          it = active.erase(it);
          continue;
        }
        if (file->key == key)
          return Ref<RiveFile>(file);
        ++it;
      }
    }
    auto backend = std::make_unique<Backend>();
    if (!backend->initialize())
      return {};
    auto loader = rive::make_rcp<MediaLoader>();
    loader->assets = assets;
    backend->file = rive::File::import({bytes.ptr(), size_t(bytes.size())}, backend->ctx.get(),
                                       nullptr, loader.get());
    loader->assets = Dictionary();
    if (!backend->file || loader->failed)
      return {};
    Ref<RiveFile> result;
    result.instantiate();
    result->gpu = std::move(backend);
    result->key = key;
    if (!key.is_empty())
      active.push_back(result->get_instance_id());
#ifdef ATLAS_SHA256
    ++imports;
#endif
    return result;
  }
};

using VM = rive::ViewModelInstanceRuntime;
class RiveModel : public RefCounted {
  GDCLASS(RiveModel, RefCounted)
  bool valid() const {
    return RenderingServer::get_singleton()->is_on_render_thread() && vm && !owner->gpu->failed;
  }
  rive::ViewModelInstanceListRuntime *list(const String &path) const {
    return valid() && !path.is_empty() ? vm->propertyList(path.utf8().get_data()) : nullptr;
  }

protected:
  static void _bind_methods() {
    ClassDB::bind_static_method("RiveModel", D_METHOD("create", "file", "model", "instance"),
                                &RiveModel::create, DEFVAL(String()));
    ClassDB::bind_method(D_METHOD("read", "path"), &RiveModel::read);
    ClassDB::bind_method(D_METHOD("write", "path", "value"), &RiveModel::write);
    ClassDB::bind_method(D_METHOD("fire", "path"), &RiveModel::fire);
    ClassDB::bind_method(D_METHOD("nested", "path"), &RiveModel::nested);
    ClassDB::bind_method(D_METHOD("replace", "path", "model", "instance"), &RiveModel::replace,
                         DEFVAL(String()));
    ClassDB::bind_method(D_METHOD("item", "path", "index"), &RiveModel::item);
    ClassDB::bind_method(D_METHOD("insert", "path", "index", "model", "instance"),
                         &RiveModel::insert, DEFVAL(String()));
    ClassDB::bind_method(D_METHOD("remove", "path", "index"), &RiveModel::remove);
    ClassDB::bind_method(D_METHOD("swap_items", "path", "a", "b"), &RiveModel::swap_items);
    ClassDB::bind_method(D_METHOD("take_changes", "path"), &RiveModel::take_changes);
  }

public:
  Ref<RiveFile> owner;
  rive::rcp<VM> vm;
  static Ref<RiveModel> wrap(const Ref<RiveFile> &file, rive::rcp<VM> instance) {
    if (!instance)
      return {};
    Ref<RiveModel> result;
    result.instantiate();
    result->owner = file;
    result->vm = std::move(instance);
    return result;
  }
  static Ref<RiveModel> create(const Ref<RiveFile> &file, const String &model,
                               const String &instance) {
    if (!RenderingServer::get_singleton()->is_on_render_thread() || file.is_null() || !file->gpu ||
        file->gpu->failed)
      return {};
    auto &source = file->gpu->file;
    std::string name = model.utf8().get_data();
    auto def = source->viewModel(name);
    if (!def)
      return {};
    auto value = instance.is_empty()
                     ? source->createDefaultViewModelInstance(def)
                     : source->createViewModelInstance(name, instance.utf8().get_data());
    return value ? wrap(file, rive::make_rcp<VM>(value)) : Ref<RiveModel>();
  }
  Variant read(const String &path) const;
  bool write(const String &path, const Variant &value);
  bool fire(const String &path) {
    auto t = valid() && !path.is_empty() ? vm->propertyTrigger(path.utf8().get_data()) : nullptr;
    if (!t)
      return false;
    t->trigger();
    return true;
  }
  bool take_changes(const String &path) {
    auto p = valid() ? vm->property(path.utf8().get_data()) : nullptr;
    return p && p->flushChanges();
  }
  Ref<RiveModel> nested(const String &path) const {
    if (!valid() || path.is_empty())
      return {};
    return wrap(owner, vm->propertyViewModel(path.utf8().get_data()));
  }
  bool replace(const String &path, const String &model, const String &instance) {
    if (!valid() || path.is_empty())
      return false;
    auto value = create(owner, model, instance);
    return value.is_valid() && vm->replaceViewModel(path.utf8().get_data(), value->vm.get());
  }
  Ref<RiveModel> item(const String &path, int index) const {
    auto p = list(path);
    if (!p || index < 0 || size_t(index) >= p->size())
      return {};
    return wrap(owner, p->instanceAt(index));
  }
  bool insert(const String &path, int index, const String &model, const String &instance) {
    auto p = list(path);
    if (!p || index < 0 || size_t(index) > p->size())
      return false;
    auto value = create(owner, model, instance);
    return value.is_valid() && p->addInstanceAt(value->vm.get(), index);
  }
  bool remove(const String &path, int index) {
    auto p = list(path);
    if (!p || index < 0 || size_t(index) >= p->size())
      return false;
    p->removeInstanceAt(index);
    return true;
  }
  bool swap_items(const String &path, int a, int b) {
    auto p = list(path);
    if (!p || a < 0 || b < 0 || size_t(std::max(a, b)) >= p->size())
      return false;
    p->swap(a, b);
    return true;
  }
};

namespace {
struct Session {
  Ref<RiveFile> owner;
  rive::rcp<rive::AudioEngine> audio;
  std::unique_ptr<Surface> surface;
  Ref<Texture2DRD> texture;
  std::vector<Actor> actors;
  std::string artboard, state_machine;
  bool background = false;
  bool dirty = true, always_draw = false;
  int64_t submissions = 0;
#ifdef ATLAS_SHA256
  Session() { ++live.x; }
#endif
  ~Session() {
    release_surface();
#ifdef ATLAS_SHA256
    --live.x;
#endif
  }
  void release_surface() {
    if (!surface)
      return;
    owner->gpu->drain();
    texture->set_texture_rd_rid(RID());
    owner->gpu->release(std::move(surface));
  }
  bool reset_actor(Actor &actor) {
    auto &file = owner->gpu->file;
    Actor next;
    next.board = artboard.empty() ? file->artboardDefault() : file->artboardNamed(artboard);
    if (!next.board)
      return false;
    if (audio) {
      next.board->audioEngine(audio);
      next.board->volume(1);
    }
    next.machine = state_machine.empty() ? next.board->stateMachineAt(0)
                                         : next.board->stateMachineNamed(state_machine);
    if (!next.machine)
      return false;
    if (auto vm = file->createDefaultViewModelInstance(next.board.get())) {
      next.machine->bindViewModelInstance(vm);
      next.model = rive::make_rcp<rive::ViewModelInstanceRuntime>(vm);
    } else {
      for (auto &name : file->globalViewModelNames()) {
        auto def = file->viewModel(name);
        if (!def)
          continue;
        auto global = file->createDefaultViewModelInstance(def);
        if (global)
          next.machine->setGlobalViewModelInstance(name, global);
      }
      next.machine->bind();
    }
    if (!background)
      for (auto paint : next.board->shapePaints())
        paint->isVisible(false);
    // Keep the clip and region. Destroy the old machine before its board.
    actor.board.swap(next.board);
    actor.machine.swap(next.machine);
    std::swap(actor.model, next.model);
    actor.watched.clear();
    actor.resize();
    dirty = true;
    return true;
  }

  bool pack(const PackedVector2Array &sizes, int pad) {
    const int n = sizes.size();
    if (n < 1 || n > 16)
      return false;
    int order[16];
    Rect2 rects[16];
    for (int i = 0; i < n; ++i) {
      Vector2 v = sizes[i];
      if (!v.is_finite() || v != v.floor() || v.x < 64 || v.y < 64 || v.x > 512 || v.y > 512)
        return false;
      order[i] = i;
    }
    std::sort(order, order + n, [&](int a, int b) {
      return sizes[a].y == sizes[b].y ? a < b : sizes[a].y > sizes[b].y;
    });
    const int cols = std::ceil(std::sqrt(n));
    int x = 0, y = 0, w = 0, h = 0;
    for (int j = 0; j < n; ++j) {
      if (j % cols == 0) {
        x = 0;
        y = h;
      }
      int i = order[j];
      rects[i] = Rect2(Vector2(x + pad, y + pad), sizes[i]);
      x += int(sizes[i].x) + 2 * pad;
      w = std::max(w, x);
      h = std::max(h, y + int(sizes[i].y) + 2 * pad);
    }
    auto &gpu = *owner->gpu;
    const int previous = actors.size();
    for (int i = previous; i < n; ++i) {
      Actor a;
      if (!reset_actor(a)) {
        actors.resize(previous);
        return false;
      }
      actors.push_back(std::move(a));
    }
    auto next = gpu.take(w, h, bool(surface));
    if (!next) {
      actors.resize(previous);
      return false;
    }
    release_surface();
    surface = std::move(next);
    actors.resize(n);
    for (int i = 0; i < n; ++i) {
      auto &a = actors[i];
      a.region = rects[i];
      a.resize();
      a.clip = gpu.ctx->makeEmptyRenderPath();
      a.clip->addRect(a.region.position.x, a.region.position.y, a.region.size.x, a.region.size.y);
    }
    texture.instantiate();
    texture->set_texture_rd_rid(surface->rid);
    dirty = true;
    return true;
  }

  bool draw() {
    auto &gpu = *owner->gpu;
    if (gpu.failed)
      return false;
    if (!always_draw && !dirty)
      return true;
    if (!gpu.draw(*surface, actors)) {
      gpu.failed = true;
      return false;
    }
    dirty = false;
    ++submissions;
    return true;
  }
};

bool Backend::draw(Surface &surface, std::vector<Actor> &actors) {
  auto &target = surface.target;
  int slot = serial % slots;
#ifdef RIVE_METAL
  if (pending[slot]) {
    [pending[slot] waitUntilCompleted];
    if (pending[slot].status != MTLCommandBufferStatusCompleted)
      return false;
  }
  auto cmd = [queue commandBuffer];
  if (!cmd)
    return false;
#else
  if (serial >= slots && (vkWaitForFences(device, 1, &fences[slot], VK_TRUE, UINT64_MAX) ||
                          vkResetFences(device, 1, &fences[slot])))
    return false;
  auto cmd = buffers[slot];
  VkCommandBufferBeginInfo bi{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
  if (vkBeginCommandBuffer(cmd, &bi))
    return false;
#endif
  RenderContext::FrameDescriptor fd{};
  fd.renderTargetWidth = target->width();
  fd.renderTargetHeight = target->height();
  ctx->beginFrame(fd);
  for (auto &a : actors) {
    rive::RiveRenderer r(ctx.get());
    r.clipPath(a.clip.get());
    r.transform(a.transform());
    a.board->draw(&r);
  }
  RenderContext::FlushResources flush{};
  flush.renderTarget = target.get();
  flush.currentFrameNumber = ++serial;
  flush.safeFrameNumber = serial > slots ? serial - slots : 0;
#ifdef RIVE_METAL
  flush.externalCommandBuffer = (__bridge void *)cmd;
  ctx->flush(flush);
  pending[slot] = cmd;
  [cmd commit];
#else
  flush.externalCommandBuffer = cmd;
  ctx->flush(flush);
  target->accessTargetImage(
      cmd,
      {VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
       VK_ACCESS_SHADER_READ_BIT, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
      vkutil::ImageAccessAction::preserveContents);
  if (vkEndCommandBuffer(cmd))
    return false;
  if (rive_godot_vk_submit_v2(uint64_t(queue), uint64_t(cmd), uint64_t(fences[slot]),
                              surface.rid.get_id()))
    return false;
#endif
  return true;
}
} // namespace

class RiveAtlas : public RefCounted {
  GDCLASS(RiveAtlas, RefCounted)
  std::unique_ptr<Session> session;
  Actor *actor(int64_t i) const {
    if (!RenderingServer::get_singleton()->is_on_render_thread() || !session || i < 0 ||
        size_t(i) >= session->actors.size())
      return nullptr;
    return &session->actors[i];
  }

protected:
  static void _bind_methods() {
    ClassDB::bind_method(
        D_METHOD("open", "bytes", "count", "artboard", "state_machine", "background", "tile_size"),
        &RiveAtlas::open, DEFVAL(String()), DEFVAL(String()), DEFVAL(false), DEFVAL(512));
    ClassDB::bind_method(D_METHOD("open_file", "file", "count", "artboard", "state_machine",
                                  "background", "tile_size"),
                         &RiveAtlas::open_file, DEFVAL(String()), DEFVAL(String()), DEFVAL(false),
                         DEFVAL(512));
    ClassDB::bind_method(D_METHOD("open_tiles", "file", "sizes", "artboard", "state_machine",
                                  "background", "single_padding"),
                         &RiveAtlas::open_tiles, DEFVAL(String()), DEFVAL(String()), DEFVAL(false),
                         DEFVAL(0));
    ClassDB::bind_method(D_METHOD("set_layout", "index", "fit", "alignment", "scale"),
                         &RiveAtlas::set_layout, DEFVAL(Vector2()), DEFVAL(1.0));
    ClassDB::bind_method(D_METHOD("repack", "sizes"), &RiveAtlas::repack);
    ADD_SIGNAL(MethodInfo("repacked", PropertyInfo(Variant::OBJECT, "texture",
                                                   PROPERTY_HINT_RESOURCE_TYPE, "Texture2DRD")));
    ClassDB::bind_method(D_METHOD("reset_actor", "index"), &RiveAtlas::reset_actor);
    ClassDB::bind_method(D_METHOD("region", "index"), &RiveAtlas::region);
    ClassDB::bind_method(D_METHOD("pointer", "index", "phase", "point", "id", "button", "time"),
                         &RiveAtlas::pointer, DEFVAL(0), DEFVAL(0), DEFVAL(0.0));
    ClassDB::bind_method(D_METHOD("hit_test", "index", "point"), &RiveAtlas::hit_test);
    ClassDB::bind_method(D_METHOD("scroll", "index", "point", "delta", "time"), &RiveAtlas::scroll,
                         DEFVAL(0.0));
    ClassDB::bind_method(D_METHOD("key_input", "index", "key", "modifiers", "pressed", "repeat"),
                         &RiveAtlas::key_input, DEFVAL(false));
    ClassDB::bind_method(D_METHOD("text_input", "index", "text"), &RiveAtlas::text_input);
    ClassDB::bind_method(D_METHOD("enable_audio", "sample_rate"), &RiveAtlas::enable_audio,
                         DEFVAL(48000));
    ClassDB::bind_method(D_METHOD("read_audio", "frames"), &RiveAtlas::read_audio);
    ClassDB::bind_method(D_METHOD("play_audio", "index", "name"), &RiveAtlas::play_audio);
    ClassDB::bind_method(D_METHOD("text_run", "index", "name", "path"), &RiveAtlas::text_run,
                         DEFVAL(String()));
    ClassDB::bind_method(D_METHOD("set_text_run", "index", "name", "text", "path"),
                         &RiveAtlas::set_text_run, DEFVAL(String()));
    ClassDB::bind_method(D_METHOD("input_value", "index", "name", "path"), &RiveAtlas::input_value,
                         DEFVAL(String()));
    ClassDB::bind_method(D_METHOD("set_number", "index", "name", "value", "path"),
                         &RiveAtlas::set_number, DEFVAL(String()));
    ClassDB::bind_method(D_METHOD("fire", "index", "name", "path"), &RiveAtlas::fire,
                         DEFVAL(String()));
    ClassDB::bind_method(D_METHOD("read_property", "index", "path"), &RiveAtlas::read_property);
    ClassDB::bind_method(D_METHOD("model", "index", "global_name"), &RiveAtlas::model,
                         DEFVAL(String()));
    ClassDB::bind_method(D_METHOD("bind_model", "index", "model", "global_name"),
                         &RiveAtlas::bind_model, DEFVAL(String()));
    ClassDB::bind_method(D_METHOD("watch_property", "index", "path", "enabled"),
                         &RiveAtlas::watch_property, DEFVAL(true));
    ADD_SIGNAL(MethodInfo("property_changed", PropertyInfo(Variant::INT, "index"),
                          PropertyInfo(Variant::STRING, "path"),
                          PropertyInfo(Variant::NIL, "value", PROPERTY_HINT_NONE, "",
                                       PROPERTY_USAGE_NIL_IS_VARIANT)));
    ClassDB::bind_method(D_METHOD("write_property", "index", "path", "value"),
                         &RiveAtlas::write_property);
    ClassDB::bind_method(D_METHOD("fire_property", "index", "path"), &RiveAtlas::fire_property);
    ADD_SIGNAL(MethodInfo(
        "rive_event", PropertyInfo(Variant::INT, "index"), PropertyInfo(Variant::STRING, "name"),
        PropertyInfo(Variant::DICTIONARY, "properties"), PropertyInfo(Variant::FLOAT, "delay")));
    ClassDB::bind_method(D_METHOD("set_bool", "index", "name", "value", "path"),
                         &RiveAtlas::set_bool, DEFVAL(String()));
    ClassDB::bind_method(D_METHOD("animations", "index"), &RiveAtlas::animations);
    ClassDB::bind_method(D_METHOD("advance", "seconds", "render"), &RiveAtlas::advance,
                         DEFVAL(true));
    ClassDB::bind_method(D_METHOD("render_pending"), &RiveAtlas::render_pending);
    ClassDB::bind_method(D_METHOD("set_always_draw", "enabled"), &RiveAtlas::set_always_draw);
    ClassDB::bind_method(D_METHOD("draw_count"), &RiveAtlas::draw_count);
    ClassDB::bind_method(D_METHOD("close"), &RiveAtlas::close);
#ifdef ATLAS_SHA256
    ClassDB::bind_static_method("RiveAtlas", D_METHOD("live_counts"), &RiveAtlas::live_counts);
    ClassDB::bind_static_method("RiveAtlas", D_METHOD("source_hash"), &RiveAtlas::source_hash);
    ClassDB::bind_static_method("RiveAtlas", D_METHOD("footprint_kib"), &RiveAtlas::footprint_kib);
#endif
  }

public:
  ~RiveAtlas() {
    if (!session)
      return;
    auto rs = RenderingServer::get_singleton();
    if (!rs || !rs->is_on_render_thread()) {
      session.release();
      ERR_PRINT("RiveAtlas destroyed outside the render thread; leaking session to avoid unsafe "
                "GPU teardown");
    }
  }
#ifdef ATLAS_SHA256
  static Vector2i live_counts() {
    ERR_FAIL_COND_V(!RenderingServer::get_singleton()->is_on_render_thread(), Vector2i(-1, -1));
    return live;
  }
  static String source_hash() { return ATLAS_SHA256; }
  static int64_t footprint_kib() {
#ifdef RIVE_METAL
    task_vm_info_data_t info{};
    mach_msg_type_number_t count = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &count) == KERN_SUCCESS)
      return info.phys_footprint / 1024;
#endif
    return -1;
  }
#endif
  bool reset_actor(int64_t i) {
    auto a = actor(i);
    return a && session->reset_actor(*a);
  }
  Ref<Texture2DRD> open(const PackedByteArray &bytes, int64_t count, const String &artboard,
                        const String &state_machine, bool background, int64_t size) {
    if (!RenderingServer::get_singleton()->is_on_render_thread() || session || bytes.is_empty() ||
        count < 1 || count > 16 || size < 64 || size > 512)
      return {};
    return open_file(RiveFile::acquire(bytes), count, artboard, state_machine, background, size);
  }
  Ref<Texture2DRD> open_file(const Ref<RiveFile> &file, int64_t count, const String &artboard,
                             const String &state_machine, bool background, int64_t size) {
    if (count < 1 || count > 16 || size < 64 || size > 512)
      return {};
    PackedVector2Array sizes;
    sizes.resize(count);
    sizes.fill(Vector2(size, size));
    return open_tiles(file, sizes, artboard, state_machine, background, 2);
  }
  Ref<Texture2DRD> open_tiles(const Ref<RiveFile> &file, const PackedVector2Array &sizes,
                              const String &artboard, const String &state_machine, bool background,
                              int pad = 0) {
    auto rs = RenderingServer::get_singleton();
    if (!rs->is_on_render_thread() || session || file.is_null() || !file->gpu ||
        file->gpu->failed || file->gpu->rd != rs->get_rendering_device() || pad < 0 || pad > 8)
      return {};
    auto s = std::make_unique<Session>();
    s->owner = file;
    s->artboard = artboard.utf8().get_data();
    s->state_machine = state_machine.utf8().get_data();
    s->background = background;
    if (!s->pack(sizes, sizes.size() > 1 ? 2 : pad))
      return {};
    session = std::move(s);
    return session->texture;
  }
  bool set_layout(int64_t i, int fit, Vector2 alignment, float scale) {
    auto a = actor(i);
    if (!a || fit < 0 || fit > 7 || !alignment.is_finite() || std::abs(alignment.x) > 1 ||
        std::abs(alignment.y) > 1 || !std::isfinite(scale) || scale < 0.01f || scale > 100)
      return false;
    if (a->fit == rive::Fit::layout)
      a->board->resetSize();
    a->fit = rive::Fit(fit);
    a->alignment = rive::Alignment(alignment.x, alignment.y);
    a->scale = scale;
    a->resize();
    session->dirty = true;
    return true;
  }
  Ref<Texture2DRD> repack(const PackedVector2Array &sizes) {
    if (!actor(0) || !session->pack(sizes, sizes.size() > 1 ? 2 : 0))
      return {};
    auto texture = session->texture;
    Ref<RiveAtlas> keep_alive(this);
    emit_signal("repacked", texture);
    return texture;
  }
  Rect2 region(int64_t i) const {
    auto a = actor(i);
    return a ? a->region : Rect2();
  }
  bool hit_test(int64_t i, Vector2 p) const {
    auto a = actor(i);
    return a && p.is_finite() && Rect2(Vector2(), a->region.size).has_point(p) &&
           a->machine->hitTestBounded(a->point(p));
  }
  int pointer(int64_t i, const String &phase, Vector2 p, int64_t id, int button, float time) {
    auto a = actor(i);
    if (!a || !p.is_finite() || id < 0 || id > INT32_MAX || button < 0 || button > 2 ||
        !std::isfinite(time))
      return 0;
    auto pos = a->point(p);
    auto &m = *a->machine;
    if (phase == "down")
      return int(m.pointerDown(pos, id, rive::PointerButton(button)));
    if (phase == "move")
      return int(m.pointerMove(pos, time, id));
    if (phase == "up")
      return int(m.pointerUp(pos, id, rive::PointerButton(button)));
    if (phase == "exit")
      return int(m.pointerExit(pos, id));
    if (phase == "cancel")
      m.pointerCancel(pos, id);
    return 0;
  }
  int scroll(int64_t i, Vector2 p, Vector2 delta, float time) {
    auto a = actor(i);
    if (!a || !p.is_finite() || !delta.is_finite() || !std::isfinite(time))
      return 0;
    rive::ScrollEvent event;
    event.delta = a->point(delta) - a->point(Vector2());
    return int(a->machine->pointerScroll(a->point(p), event, time));
  }
  bool key_input(int64_t i, int key, int modifiers, bool pressed, bool repeat) {
    auto a = actor(i);
    return a && key >= 0 && key <= 348 && modifiers >= 0 && modifiers < 16 &&
           a->machine->hostedKeyInput(rive::Key(key), rive::KeyModifiers(modifiers), pressed,
                                      repeat);
  }
  bool text_input(int64_t i, const String &text) {
    auto a = actor(i);
    return a && a->machine->textInput(text.utf8().get_data());
  }
  bool enable_audio(int rate) {
    if (!actor(0) || rate < 8000 || rate > 96000)
      return false;
    if (session->audio)
      return session->audio->sampleRate() == rate;
    session->audio = rive::AudioEngine::Make(2, rate);
    if (!session->audio)
      return false;
    for (auto &a : session->actors) {
      a.board->audioEngine(session->audio);
      a.board->volume(1);
    }
    return true;
  }
  PackedVector2Array read_audio(int frames) {
    PackedVector2Array samples;
    if (!actor(0) || !session->audio || frames < 1 || frames > 8192)
      return samples;
    PackedFloat32Array buffer;
    buffer.resize(frames * 2);
    uint64_t read = 0;
    if (!session->audio->readAudioFrames(buffer.ptrw(), frames, &read))
      return samples;
    samples.resize(read);
    auto dst = samples.ptrw();
    auto src = buffer.ptr();
    for (uint64_t i = 0; i < read; ++i)
      dst[i] = Vector2(src[2 * i], src[2 * i + 1]);
    return samples;
  }
  bool play_audio(int64_t i, const String &name) {
    auto a = actor(i);
    if (!a || !session->audio)
      return false;
    auto event = a->board->find<rive::AudioEvent>(name.utf8().get_data());
    if (!event)
      return false;
    event->play();
    return true;
  }
  rive::TextValueRun *run(int64_t i, const String &name, const String &path) const {
    auto a = actor(i);
    if (!a)
      return nullptr;
    return path.is_empty() ? a->board->find<rive::TextValueRun>(name.utf8().get_data())
                           : a->board->getTextRun(name.utf8().get_data(), path.utf8().get_data());
  }
  Variant text_run(int64_t i, const String &name, const String &path) const {
    auto r = run(i, name, path);
    if (!r)
      return {};
    return String::utf8(r->text().c_str());
  }
  bool set_text_run(int64_t i, const String &name, const String &text, const String &path) {
    auto r = run(i, name, path);
    if (!r)
      return false;
    r->text(text.utf8().get_data());
    session->dirty = true;
    return true;
  }
  Variant input_value(int64_t i, const String &name, const String &path) const {
    auto a = actor(i);
    if (!a)
      return {};
    auto key = name.utf8(), nested = path.utf8();
    if (auto b = path.is_empty() ? a->machine->getBool(key.get_data())
                                 : a->board->getBool(key.get_data(), nested.get_data()))
      return b->value();
    if (auto n = path.is_empty() ? a->machine->getNumber(key.get_data())
                                 : a->board->getNumber(key.get_data(), nested.get_data()))
      return n->value();
    return {};
  }
  bool set_number(int64_t i, const String &name, float value, const String &path) {
    auto a = actor(i);
    if (!a)
      return false;
    auto n = path.is_empty() ? a->machine->getNumber(name.utf8().get_data())
                             : a->board->getNumber(name.utf8().get_data(), path.utf8().get_data());
    if (!n || !std::isfinite(value))
      return false;
    n->value(value);
    return true;
  }
  bool fire(int64_t i, const String &name, const String &path) {
    auto a = actor(i);
    if (!a)
      return false;
    auto t = path.is_empty() ? a->machine->getTrigger(name.utf8().get_data())
                             : a->board->getTrigger(name.utf8().get_data(), path.utf8().get_data());
    if (!t)
      return false;
    t->fire();
    return true;
  }
  Ref<RiveModel> model(int64_t i, const String &global = {}) const {
    auto a = actor(i);
    if (!a)
      return {};
    if (global.is_empty())
      return RiveModel::wrap(session->owner, a->model);
    auto v = a->machine->globalViewModelInstance(global.utf8().get_data());
    return v ? RiveModel::wrap(session->owner, rive::make_rcp<VM>(v)) : Ref<RiveModel>();
  }
  bool bind_model(int64_t i, const Ref<RiveModel> &value, const String &global) {
    auto a = actor(i);
    if (!a || value.is_null() || value->owner != session->owner || !value->vm)
      return false;
    auto v = value->vm->instance();
    if (!global.is_empty()) {
      if (!a->machine->setGlobalViewModelInstance(global.utf8().get_data(), v))
        return false;
      a->machine->bind();
    } else {
      if (v->viewModel() != session->owner->gpu->file->viewModel(size_t(a->board->viewModelId())))
        return false;
      a->machine->bindViewModelInstance(v);
      a->model = rive::make_rcp<VM>(v);
      a->watched.clear();
    }
    session->dirty = true;
    return true;
  }
  bool watch_property(int64_t i, const String &path, bool enabled) {
    auto a = actor(i);
    if (!a || !a->model || path.is_empty())
      return false;
    auto idx = a->watched.find(path);
    if (!enabled) {
      if (idx >= 0)
        a->watched.remove_at(idx);
      return idx >= 0;
    }
    if (idx >= 0)
      return true;
    auto p = a->model->property(path.utf8().get_data());
    if (!p)
      return false;
    p->clearChanges();
    a->watched.append(path);
    return true;
  }
  Variant read_property(int64_t i, const String &path) const {
    auto a = actor(i);
    return a && a->model && !path.is_empty() ? read_value(*a->model, path) : Variant();
  }
  static Variant read_value(VM &vm, const String &path) {
    std::string key = path.utf8().get_data();
    if (auto p = vm.propertyBoolean(key))
      return p->value();
    if (auto p = vm.propertyNumber(key))
      return p->value();
    if (auto p = vm.propertyString(key))
      return String::utf8(p->value().c_str());
    if (auto p = vm.propertyEnum(key))
      return String::utf8(p->value().c_str());
    if (auto p = vm.propertyColor(key))
      return from_argb(p->value());
    if (auto p = vm.propertyList(key))
      return int64_t(p->size());
    if (auto p = vm.propertyArtboard(key))
      return String::utf8(p->artboardName().c_str());
    return {};
  }
  bool write_property(int64_t i, const String &path, const Variant &value) {
    auto a = actor(i);
    if (!a || !a->model || path.is_empty())
      return false;
    return write_value(*a->model, *session->owner->gpu, path, value);
  }
  static bool write_value(VM &vm, Backend &gpu, const String &path, const Variant &value) {
    std::string key = path.utf8().get_data();
    switch (value.get_type()) {
    case Variant::PACKED_BYTE_ARRAY: {
      PackedByteArray bytes = value;
      if (bytes.is_empty())
        return false;
      rive::Span<const uint8_t> data(bytes.ptr(), bytes.size());
      if (auto p = vm.propertyImage(key)) {
        auto image = gpu.ctx->decodeImage(data);
        if (!image)
          return false;
        p->value(image.get());
        return true;
      }
      if (auto p = vm.propertyFont(key)) {
        auto font = gpu.ctx->decodeFont(data);
        if (!font)
          return false;
        p->value(font.get());
        return true;
      }
      break;
    }
    case Variant::BOOL:
      if (auto p = vm.propertyBoolean(key)) {
        p->value(bool(value));
        return true;
      }
      break;
    case Variant::FLOAT:
    case Variant::INT:
      if (auto p = vm.propertyNumber(key); p && std::isfinite(float(value))) {
        p->value(float(value));
        return true;
      }
      break;
    case Variant::COLOR:
      if (auto p = vm.propertyColor(key)) {
        p->value(Color(value).to_argb32());
        return true;
      }
      break;
    case Variant::STRING: {
      std::string text = String(value).utf8().get_data();
      if (auto p = vm.propertyArtboard(key)) {
        auto board = gpu.file->bindableArtboardNamed(text);
        if (!board)
          return false;
        p->value(board);
        return true;
      }
      if (auto p = vm.propertyString(key)) {
        p->value(text);
        return true;
      }
      if (auto p = vm.propertyEnum(key)) {
        auto options = p->values();
        if (std::find(options.begin(), options.end(), text) == options.end())
          return false;
        p->value(text);
        return true;
      }
      break;
    }
    default:
      break;
    }
    return false;
  }
  bool fire_property(int64_t i, const String &path) {
    auto a = actor(i);
    auto t = a && a->model && !path.is_empty() ? a->model->propertyTrigger(path.utf8().get_data())
                                               : nullptr;
    if (!t)
      return false;
    t->trigger();
    return true;
  }
  bool set_bool(int64_t i, const String &name, bool value, const String &path) {
    auto a = actor(i);
    if (!a)
      return false;
    auto input = path.is_empty()
                     ? a->machine->getBool(name.utf8().get_data())
                     : a->board->getBool(name.utf8().get_data(), path.utf8().get_data());
    if (!input)
      return false;
    input->value(value);
    return true;
  }
  PackedStringArray animations(int64_t i) const {
    PackedStringArray names;
    auto a = actor(i);
    if (a)
      for (size_t j = 0; j < a->machine->currentAnimationCount(); ++j)
        names.append(String::utf8(a->machine->currentAnimationByIndex(j)->name().c_str()));
    return names;
  }
  int64_t draw_count() const { return actor(0) ? session->submissions : 0; }
  void set_always_draw(bool enabled) {
    if (actor(0))
      session->always_draw = enabled;
  }
  bool render_pending() {
    if (!actor(0))
      return false;
    bool ok;
#ifdef RIVE_METAL
    @autoreleasepool {
      ok = session->draw();
    }
#else
    ok = session->draw();
#endif
    if (!ok)
      close();
    return ok;
  }
  bool advance(double seconds, bool render) {
    if (!actor(0) || !std::isfinite(seconds) || seconds < 0 || seconds > 1)
      return false;
    // Rive consumes pending reports on advance. Copy them before drawing and let
    // Godot callbacks close the session only once all GPU work is submitted.
    struct Report {
      int index;
      String name;
      Dictionary properties;
      float delay;
    };
    std::vector<Report> events;
    for (int i = 0; i < int(session->actors.size()); ++i) {
      auto &m = *session->actors[i].machine;
      for (size_t j = 0; j < m.reportedEventCount(); ++j) {
        auto report = m.reportedEventAt(j);
        if (auto e = report.event())
          events.push_back(
              {i, String::utf8(e->name().c_str()), event_properties(e), report.secondsDelay()});
      }
    }
    for (auto &a : session->actors) {
      a.machine->advanceAndApply(seconds);
      session->dirty |= a.board->didChange();
    }
    if (render && !render_pending())
      return false;
    struct Change {
      int index;
      String path;
      Variant value;
    };
    std::vector<Change> changes;
    for (int i = 0; i < int(session->actors.size()); ++i) {
      auto &a = session->actors[i];
      for (const auto &path : a.watched) {
        auto p = a.model->property(path.utf8().get_data());
        if (p && p->flushChanges())
          changes.push_back({i, path, read_property(i, path)});
      }
    }
    if (events.empty() && changes.empty())
      return true;
    // A callback may drop the host's last reference before the batch ends.
    Ref<RiveAtlas> keep_alive(this);
    for (auto &e : events)
      emit_signal("rive_event", e.index, e.name, e.properties, e.delay);
    for (auto &c : changes)
      emit_signal("property_changed", c.index, c.path, c.value);
    return true;
  }
  void close() {
    ERR_FAIL_COND(!RenderingServer::get_singleton()->is_on_render_thread());
    session.reset();
  }
};

Variant RiveModel::read(const String &path) const {
  return valid() && !path.is_empty() ? RiveAtlas::read_value(*vm, path) : Variant();
}
bool RiveModel::write(const String &path, const Variant &value) {
  return valid() && !path.is_empty() && RiveAtlas::write_value(*vm, *owner->gpu, path, value);
}

extern "C" GDExtensionBool GDE_EXPORT rive_atlas_init(GDExtensionInterfaceGetProcAddress api,
                                                      GDExtensionClassLibraryPtr lib,
                                                      GDExtensionInitialization *init) {
  GDExtensionBinding::InitObject plugin(api, lib, init);
  plugin.register_initializer([](ModuleInitializationLevel level) {
    if (level == MODULE_INITIALIZATION_LEVEL_SCENE) {
      GDREGISTER_CLASS(RiveFile);
      GDREGISTER_CLASS(RiveModel);
      GDREGISTER_CLASS(RiveAtlas);
    }
  });
  plugin.register_terminator([](ModuleInitializationLevel) {});
  plugin.set_minimum_library_initialization_level(MODULE_INITIALIZATION_LEVEL_SCENE);
  return plugin.init();
}
