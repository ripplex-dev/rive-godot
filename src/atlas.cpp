#include <godot_cpp/classes/rd_texture_format.hpp>
#include <godot_cpp/classes/rd_texture_view.hpp>
#include <godot_cpp/classes/rendering_server.hpp>
#include <godot_cpp/classes/texture2drd.hpp>
#include <godot_cpp/godot.hpp>
#include <rive/animation/linear_animation_instance.hpp>
#include <rive/animation/state_machine_input_instance.hpp>
#include <rive/animation/state_machine_instance.hpp>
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

  // Inverse of the centered Fit::contain used by draw(), in tile-local pixels.
  rive::Vec2D point(Vector2 p) const {
    auto b = board->bounds();
    float scale = std::max(b.width(), b.height()) / region.size.x;
    return {b.minX + b.width() / 2 + (p.x - region.size.x / 2) * scale,
            b.minY + b.height() / 2 + (p.y - region.size.y / 2) * scale};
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

struct Session {
  RD *rd = RenderingServer::get_singleton()->get_rendering_device();
  RID rid;
  Ref<Texture2DRD> texture;
  std::unique_ptr<RenderContext> ctx;
  rive::rcp<Target> target;
  rive::rcp<rive::File> file;
  std::vector<Actor> actors;
  std::string artboard, state_machine;
  bool background = false;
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

#ifdef ATLAS_SHA256
  Session() { ++live.x; }
#endif
  ~Session() {
#ifdef RIVE_METAL
    for (auto cmd : pending)
      [cmd waitUntilCompleted];
#else
    if (pool) {
      if (serial && rive_godot_vk_submit_v2(uint64_t(queue), 0, 0, 0))
        ERR_PRINT("RiveAtlas: Vulkan queue wait failed during close");
      for (auto f : fences)
        if (f)
          vkDestroyFence(device, f, nullptr);
      vkDestroyCommandPool(device, pool, nullptr);
    }
#endif
    actors.clear();
    file = nullptr;
    target = nullptr;
    if (ctx) {
      ctx.reset();
#ifdef ATLAS_SHA256
      --live.y;
#endif
    }
    if (texture.is_valid())
      texture->set_texture_rd_rid(RID());
    if (rid.is_valid())
      rd->free_rid(rid);
#ifdef ATLAS_SHA256
    --live.x;
#endif
  }

  bool initialize(int width, int height) {
    if (!rd)
      return false;
    auto driver = RenderingServer::get_singleton()->get_current_rendering_driver_name();
    auto get = [&](RD::DriverResource r, RID id = RID()) {
      return rd->get_driver_resource(r, id, 0);
    };
#ifdef RIVE_METAL
    if (driver != "metal")
      return false;
    queue = (__bridge id<MTLCommandQueue>)(void *)get(RD::DRIVER_RESOURCE_COMMAND_QUEUE);
    if (!queue)
      return false;
    // Godot 4.8's default Metal heaps are untracked. Its render graph cannot
    // insert fences for Rive's external encoder, so import a tracked texture.
    auto desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                                                  width:width
                                                                 height:height
                                                              mipmapped:NO];
    desc.storageMode = MTLStorageModePrivate;
    desc.hazardTrackingMode = MTLHazardTrackingModeTracked;
    desc.usage = MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget | MTLTextureUsagePixelFormatView;
    auto t = [queue.device newTextureWithDescriptor:desc];
    if (!t || t.hazardTrackingMode != MTLHazardTrackingModeTracked)
      return false;
    rid = rd->texture_create_from_extension(
        RD::TEXTURE_TYPE_2D, RD::DATA_FORMAT_R8G8B8A8_UNORM, RD::TEXTURE_SAMPLES_1,
        RD::TEXTURE_USAGE_SAMPLING_BIT | RD::TEXTURE_USAGE_CAN_COPY_FROM_BIT,
        uint64_t((__bridge void *)t), width, height, 1, 1);
#else
    if (driver != "vulkan")
      return false;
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
#ifdef ATLAS_SHA256
    static dispatch_once_t once;
    dispatch_once(&once, ^{
      fprintf(stderr, "RiveAtlas Metal queue: %s\n", NSStringFromClass([queue class]).UTF8String);
    });
#endif
    ctx = RenderContextMetalImpl::MakeContext(queue.device);
    if (!ctx)
      return false;
#ifdef ATLAS_SHA256
    ++live.y;
#endif
    target = ctx->static_impl_cast<RenderContextMetalImpl>()->makeRenderTarget(t.pixelFormat, width,
                                                                               height);
    if (!target)
      return false;
    target->setTargetTexture(t);
#else
    auto instance = (VkInstance)get(RD::DRIVER_RESOURCE_TOPMOST_OBJECT);
    auto gpu = (VkPhysicalDevice)get(RD::DRIVER_RESOURCE_PHYSICAL_DEVICE);
    device = (VkDevice)get(RD::DRIVER_RESOURCE_LOGICAL_DEVICE);
    queue = (VkQueue)get(RD::DRIVER_RESOURCE_COMMAND_QUEUE);
    auto image = (VkImage)get(RD::DRIVER_RESOURCE_TEXTURE, rid);
    auto imageView = (VkImageView)get(RD::DRIVER_RESOURCE_TEXTURE_VIEW, rid);
    if (!instance || !gpu || !device || !queue || !image || !imageView)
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
    if (!ctx)
      return false;
#ifdef ATLAS_SHA256
    ++live.y;
#endif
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

  bool reset_actor(Actor &actor) {
    Actor next;
    next.board = artboard.empty() ? file->artboardDefault() : file->artboardNamed(artboard);
    if (!next.board)
      return false;
    next.machine = state_machine.empty() ? next.board->stateMachineAt(0)
                                         : next.board->stateMachineNamed(state_machine);
    if (!next.machine)
      return false;
    if (auto vm = file->createDefaultViewModelInstance(next.board.get())) {
      next.machine->bindViewModelInstance(vm);
      next.model = rive::make_rcp<rive::ViewModelInstanceRuntime>(vm);
    }
    if (!background)
      for (auto paint : next.board->shapePaints())
        paint->isVisible(false);
    // Keep the clip and region. Destroy the old machine before its board.
    actor.board.swap(next.board);
    actor.machine.swap(next.machine);
    std::swap(actor.model, next.model);
    return true;
  }

  bool draw(float dt) {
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
      a.machine->advanceAndApply(dt);
      rive::RiveRenderer r(ctx.get());
      r.clipPath(a.clip.get());
      auto p = a.region.position, end = a.region.get_end();
      r.align(rive::Fit::contain, rive::Alignment::center, {p.x, p.y, end.x, end.y},
              a.board->bounds());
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
    target->accessTargetImage(cmd,
                              {VK_PIPELINE_STAGE_ALL_GRAPHICS_BIT | VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                               VK_ACCESS_SHADER_READ_BIT,
                               VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL},
                              vkutil::ImageAccessAction::preserveContents);
    if (vkEndCommandBuffer(cmd))
      return false;
    if (rive_godot_vk_submit_v2(uint64_t(queue), uint64_t(cmd), uint64_t(fences[slot]), rid.get_id()))
      return false;
#endif
    return true;
  }
};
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
    ClassDB::bind_method(D_METHOD("input_value", "index", "name"), &RiveAtlas::input_value);
    ClassDB::bind_method(D_METHOD("set_number", "index", "name", "value"), &RiveAtlas::set_number);
    ClassDB::bind_method(D_METHOD("fire", "index", "name"), &RiveAtlas::fire);
    ClassDB::bind_method(D_METHOD("read_property", "index", "path"), &RiveAtlas::read_property);
    ClassDB::bind_method(D_METHOD("write_property", "index", "path", "value"),
                         &RiveAtlas::write_property);
    ClassDB::bind_method(D_METHOD("fire_property", "index", "path"), &RiveAtlas::fire_property);
    ADD_SIGNAL(MethodInfo(
        "rive_event", PropertyInfo(Variant::INT, "index"), PropertyInfo(Variant::STRING, "name"),
        PropertyInfo(Variant::DICTIONARY, "properties"), PropertyInfo(Variant::FLOAT, "delay")));
    ClassDB::bind_method(D_METHOD("set_bool", "index", "name", "value"), &RiveAtlas::set_bool);
    ClassDB::bind_method(D_METHOD("animations", "index"), &RiveAtlas::animations);
    ClassDB::bind_method(D_METHOD("advance", "seconds"), &RiveAtlas::advance);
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
    auto s = std::make_unique<Session>();
    s->artboard = artboard.utf8().get_data();
    s->state_machine = state_machine.utf8().get_data();
    s->background = background;
    const int pad = 2, stride = size + 2 * pad;
    const int cols = std::ceil(std::sqrt(count));
    if (!s->initialize(cols * stride, ((count + cols - 1) / cols) * stride))
      return {};
    s->file = rive::File::import({bytes.ptr(), size_t(bytes.size())}, s->ctx.get());
    if (!s->file)
      return {};
    for (int i = 0; i < count; ++i) {
      Actor a;
      if (!s->reset_actor(a))
        return {};
      int x = (i % cols) * stride + pad, y = (i / cols) * stride + pad;
      a.region = Rect2(x, y, size, size);
      a.clip = s->ctx->makeEmptyRenderPath();
      a.clip->addRect(x, y, size, size);
      s->actors.push_back(std::move(a));
    }
    s->texture.instantiate();
    s->texture->set_texture_rd_rid(s->rid);
    session = std::move(s);
    return session->texture;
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
  Variant input_value(int64_t i, const String &name) const {
    auto a = actor(i);
    if (!a)
      return {};
    if (auto b = a->machine->getBool(name.utf8().get_data()))
      return b->value();
    if (auto n = a->machine->getNumber(name.utf8().get_data()))
      return n->value();
    return {};
  }
  bool set_number(int64_t i, const String &name, float value) {
    auto a = actor(i);
    auto n = a ? a->machine->getNumber(name.utf8().get_data()) : nullptr;
    if (!n || !std::isfinite(value))
      return false;
    n->value(value);
    return true;
  }
  bool fire(int64_t i, const String &name) {
    auto a = actor(i);
    auto t = a ? a->machine->getTrigger(name.utf8().get_data()) : nullptr;
    if (!t)
      return false;
    t->fire();
    return true;
  }
  Variant read_property(int64_t i, const String &path) const {
    auto a = actor(i);
    if (!a || !a->model || path.is_empty())
      return {};
    auto &vm = *a->model;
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
    return {};
  }
  bool write_property(int64_t i, const String &path, const Variant &value) {
    auto a = actor(i);
    if (!a || !a->model || path.is_empty())
      return false;
    auto &vm = *a->model;
    std::string key = path.utf8().get_data();
    switch (value.get_type()) {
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
  bool set_bool(int64_t i, const String &name, bool value) {
    auto a = actor(i);
    auto input = a ? a->machine->getBool(name.utf8().get_data()) : nullptr;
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
  bool advance(double seconds) {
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
    bool submitted;
#ifdef RIVE_METAL
    // Drain temporary Metal objects even when the host has a long-lived render loop.
    @autoreleasepool {
      submitted = session->draw(seconds);
    }
#else
    submitted = session->draw(seconds);
#endif
    if (!submitted) {
      close();
      return false;
    }
    if (events.empty())
      return true;
    // A callback may drop the host's last reference before the batch ends.
    Ref<RiveAtlas> keep_alive(this);
    for (auto &e : events)
      emit_signal("rive_event", e.index, e.name, e.properties, e.delay);
    return true;
  }
  void close() {
    ERR_FAIL_COND(!RenderingServer::get_singleton()->is_on_render_thread());
    session.reset();
  }
};

extern "C" GDExtensionBool GDE_EXPORT rive_atlas_init(GDExtensionInterfaceGetProcAddress api,
                                                      GDExtensionClassLibraryPtr lib,
                                                      GDExtensionInitialization *init) {
  GDExtensionBinding::InitObject plugin(api, lib, init);
  plugin.register_initializer([](ModuleInitializationLevel level) {
    if (level == MODULE_INITIALIZATION_LEVEL_SCENE)
      GDREGISTER_CLASS(RiveAtlas);
  });
  plugin.register_terminator([](ModuleInitializationLevel) {});
  plugin.set_minimum_library_initialization_level(MODULE_INITIALIZATION_LEVEL_SCENE);
  return plugin.init();
}
