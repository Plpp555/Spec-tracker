// Outbreak Bench - renderer setup: render passes, pipelines, descriptors, render targets and static resources.
#include "gfx/renderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#include "gfx/renderer_impl.h"

namespace ob {

namespace {

VkAttachmentDescription attachment(VkFormat f, VkAttachmentLoadOp load, VkAttachmentStoreOp store, VkImageLayout init, VkImageLayout fin) {
  VkAttachmentDescription a{};
  a.format = f;
  a.samples = VK_SAMPLE_COUNT_1_BIT;
  a.loadOp = load;
  a.storeOp = store;
  a.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
  a.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
  a.initialLayout = init;
  a.finalLayout = fin;
  return a;
}

VkSubpassDependency dep(u32 src, u32 dst, VkPipelineStageFlags ss, VkPipelineStageFlags ds, VkAccessFlags sa, VkAccessFlags da) {
  VkSubpassDependency d{};
  d.srcSubpass = src;
  d.dstSubpass = dst;
  d.srcStageMask = ss;
  d.dstStageMask = ds;
  d.srcAccessMask = sa;
  d.dstAccessMask = da;
  d.dependencyFlags = VK_DEPENDENCY_BY_REGION_BIT;
  return d;
}

VkRenderPass makePostPass(VkDevice dev, VkFormat fmt, bool load, VkImageLayout finalLayout) {
  VkAttachmentDescription a = attachment(fmt, load ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_STORE,
                                         load ? VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_UNDEFINED, finalLayout);
  VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkSubpassDescription sp{};
  sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  sp.colorAttachmentCount = 1;
  sp.pColorAttachments = &ref;
  VkSubpassDependency deps[2];
  deps[0] = dep(VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
  deps[1] = dep(0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT);
  VkRenderPassCreateInfo ci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  ci.attachmentCount = 1;
  ci.pAttachments = &a;
  ci.subpassCount = 1;
  ci.pSubpasses = &sp;
  ci.dependencyCount = 2;
  ci.pDependencies = deps;
  VkRenderPass rp;
  VK_CHECK(vkCreateRenderPass(dev, &ci, nullptr, &rp));
  return rp;
}

VkFramebuffer makeFramebuffer(VkDevice dev, VkRenderPass rp, const VkImageView* views, u32 count, u32 w, u32 h) {
  VkFramebufferCreateInfo fi{VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO};
  fi.renderPass = rp;
  fi.attachmentCount = count;
  fi.pAttachments = views;
  fi.width = w;
  fi.height = h;
  fi.layers = 1;
  VkFramebuffer fb;
  VK_CHECK(vkCreateFramebuffer(dev, &fi, nullptr, &fb));
  return fb;
}

void writeImageDescriptor(VkDevice dev, VkDescriptorSet set, u32 binding, VkImageView view, VkSampler sampler, VkImageLayout layout) {
  VkDescriptorImageInfo ii{sampler, view, layout};
  VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
  w.dstSet = set;
  w.dstBinding = binding;
  w.descriptorCount = 1;
  w.descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER;
  w.pImageInfo = &ii;
  vkUpdateDescriptorSets(dev, 1, &w, 0, nullptr);
}

void writeBufferDescriptor(VkDevice dev, VkDescriptorSet set, u32 binding, VkDescriptorType type, VkBuffer buf, VkDeviceSize range) {
  VkDescriptorBufferInfo bi{buf, 0, range};
  VkWriteDescriptorSet w{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET};
  w.dstSet = set;
  w.dstBinding = binding;
  w.descriptorCount = 1;
  w.descriptorType = type;
  w.pBufferInfo = &bi;
  vkUpdateDescriptorSets(dev, 1, &w, 0, nullptr);
}

VkDescriptorSet allocSet(GfxDevice* gfx, VkDescriptorSetLayout layout) {
  VkDescriptorSetAllocateInfo ai{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO};
  ai.descriptorPool = gfx->descriptorPool();
  ai.descriptorSetCount = 1;
  ai.pSetLayouts = &layout;
  VkDescriptorSet s;
  VK_CHECK(vkAllocateDescriptorSets(gfx->device(), &ai, &s));
  return s;
}

// Box-filtered mip chain for 1..4 channel 8-bit images.
std::vector<std::vector<u8>> buildMips(const u8* src, u32 w, u32 h, u32 ch, u32 maxLevels, std::vector<std::pair<u32, u32>>* dims) {
  std::vector<std::vector<u8>> out;
  out.emplace_back(src, src + (size_t)w * h * ch);
  dims->push_back({w, h});
  u32 cw = w, chh = h;
  while ((cw > 1 || chh > 1) && out.size() < maxLevels) {
    u32 nw = std::max(1u, cw / 2), nh = std::max(1u, chh / 2);
    std::vector<u8> next((size_t)nw * nh * ch);
    const std::vector<u8>& prev = out.back();
    for (u32 y = 0; y < nh; y++)
      for (u32 x = 0; x < nw; x++) {
        u32 x0 = std::min(x * 2, cw - 1), x1 = std::min(x * 2 + 1, cw - 1), y0 = std::min(y * 2, chh - 1), y1 = std::min(y * 2 + 1, chh - 1);
        for (u32 c = 0; c < ch; c++) {
          u32 s = prev[((size_t)y0 * cw + x0) * ch + c] + prev[((size_t)y0 * cw + x1) * ch + c] + prev[((size_t)y1 * cw + x0) * ch + c] +
                  prev[((size_t)y1 * cw + x1) * ch + c];
          next[((size_t)y * nw + x) * ch + c] = (u8)((s + 2) / 4);
        }
      }
    out.push_back(std::move(next));
    dims->push_back({nw, nh});
    cw = nw;
    chh = nh;
  }
  return out;
}

Image makeTexture(GfxDevice* gfx, const u8* data, u32 w, u32 h, u32 ch, VkFormat fmt, bool mips) {
  std::vector<std::pair<u32, u32>> dims;
  std::vector<std::vector<u8>> levels = buildMips(data, w, h, ch, mips ? 16 : 1, &dims);
  Image img = gfx->createImage(w, h, fmt, VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, (u32)levels.size(), 1);
  std::vector<GfxDevice::TexRegion> regs;
  for (size_t i = 0; i < levels.size(); i++) regs.push_back({(u32)i, 0, dims[i].first, dims[i].second, levels[i].data(), levels[i].size()});
  gfx->uploadTexture(img, regs);
  return img;
}

}  // namespace

// ------------------------------------------------------------------------------------------------------------------
bool Renderer::init(GfxDevice* gfx, const RenderConfig& cfg, std::string* error) {
  gfx_ = gfx;
  cfg_ = cfg;
  impl_ = new Impl();
  Impl& I = *impl_;
  I.gfx = gfx;
  I.dev = gfx->device();
  I.W = cfg.width;
  I.H = cfg.height;
  I.gx = (I.W + kClusterTile - 1) / kClusterTile;
  I.gy = (I.H + kClusterTile - 1) / kClusterTile;
  I.bloomLevels = clampi(cfg.bloomLevels, 2, (int)kMaxBloomLevels);
  I.dofW = (I.W + 1) / 2;
  I.dofH = (I.H + 1) / 2;
  tsPeriodMs_ = gfx->gpu().timestampPeriodNs * 1e-6;
  VkDevice dev = I.dev;

  // ---- samplers (identical on every GPU) ---------------------------------------------------------------------
  I.samLinear = gfx->createSampler(VK_FILTER_LINEAR, VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 0.f, false, 0.f);
  I.samNearest = gfx->createSampler(VK_FILTER_NEAREST, VK_FILTER_NEAREST, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 0.f, false, 0.f);
  VkFilter sf = gfx->shadowLinearFilter ? VK_FILTER_LINEAR : VK_FILTER_NEAREST;
  I.samShadow = gfx->createSampler(sf, sf, VK_SAMPLER_MIPMAP_MODE_NEAREST, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER, 0.f, true, 0.f);
  I.samRepeat = gfx->createSampler(VK_FILTER_LINEAR, VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_LINEAR, VK_SAMPLER_ADDRESS_MODE_REPEAT, 4.f, false, 16.f);
  I.samAniso = gfx->createSampler(VK_FILTER_LINEAR, VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 8.f, false, 16.f);
  I.samAtlas = gfx->createSampler(VK_FILTER_LINEAR, VK_FILTER_LINEAR, VK_SAMPLER_MIPMAP_MODE_LINEAR, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, 0.f, false, 16.f);

  // ---- descriptor set layouts ---------------------------------------------------------------------------------
  {
    VkDescriptorSetLayoutBinding b[8]{};
    const VkShaderStageFlags st = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    b[0] = {0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, 1, st, nullptr};
    for (u32 i = 1; i <= 3; i++) b[i] = {i, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, st, nullptr};
    for (u32 i = 4; i <= 7; i++) b[i] = {i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, st, nullptr};
    VkDescriptorSetLayoutCreateInfo li{VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.bindingCount = 8;
    li.pBindings = b;
    VK_CHECK(vkCreateDescriptorSetLayout(dev, &li, nullptr, &I.sceneLayout));
    VkDescriptorSetLayoutBinding pb[4]{};
    for (u32 i = 0; i < 4; i++) pb[i] = {i, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, nullptr};
    li.bindingCount = 4;
    li.pBindings = pb;
    VK_CHECK(vkCreateDescriptorSetLayout(dev, &li, nullptr, &I.postLayout));
    VkDescriptorSetLayout sl[2] = {I.sceneLayout, I.postLayout};
    VkPushConstantRange pcr{VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 64};
    VkPipelineLayoutCreateInfo pli{VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pli.setLayoutCount = 2;
    pli.pSetLayouts = sl;
    pli.pushConstantRangeCount = 1;
    pli.pPushConstantRanges = &pcr;
    VK_CHECK(vkCreatePipelineLayout(dev, &pli, nullptr, &I.pipeLayout));
  }

  // ---- render passes ------------------------------------------------------------------------------------------
  {
    // shadow
    VkAttachmentDescription a = attachment(gfx->shadowFormat, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE, VK_IMAGE_LAYOUT_UNDEFINED,
                                           VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    VkAttachmentReference dref{0, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sp{};
    sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sp.pDepthStencilAttachment = &dref;
    VkSubpassDependency deps[2];
    deps[0] = dep(VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                  VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                  VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
    deps[1] = dep(0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                  VK_ACCESS_SHADER_READ_BIT);
    VkRenderPassCreateInfo ci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    ci.attachmentCount = 1;
    ci.pAttachments = &a;
    ci.subpassCount = 1;
    ci.pSubpasses = &sp;
    ci.dependencyCount = 2;
    ci.pDependencies = deps;
    VK_CHECK(vkCreateRenderPass(dev, &ci, nullptr, &I.rpShadow));
  }
  {
    // main: HDR colour + reversed-Z depth
    VkAttachmentDescription at[2];
    at[0] = attachment(gfx->hdrFormat, VK_ATTACHMENT_LOAD_OP_DONT_CARE, VK_ATTACHMENT_STORE_OP_STORE, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
    at[1] = attachment(gfx->depthFormat, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE, VK_IMAGE_LAYOUT_UNDEFINED,
                       VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
    VkAttachmentReference cref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkAttachmentReference dref{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sp{};
    sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sp.colorAttachmentCount = 1;
    sp.pColorAttachments = &cref;
    sp.pDepthStencilAttachment = &dref;
    VkSubpassDependency deps[2];
    deps[0] = dep(VK_SUBPASS_EXTERNAL, 0,
                  VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT |
                      VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                  VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                  VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                  VK_ACCESS_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_READ_BIT |
                      VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT);
    deps[1] = dep(0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_LATE_FRAGMENT_TESTS_BIT,
                  VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT,
                  VK_ACCESS_SHADER_READ_BIT);
    VkRenderPassCreateInfo ci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    ci.attachmentCount = 2;
    ci.pAttachments = at;
    ci.subpassCount = 1;
    ci.pSubpasses = &sp;
    ci.dependencyCount = 2;
    ci.pDependencies = deps;
    VK_CHECK(vkCreateRenderPass(dev, &ci, nullptr, &I.rpMain));
  }
  I.rpHdr = makePostPass(dev, gfx->hdrFormat, false, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  I.rpHdrLoad = makePostPass(dev, gfx->hdrFormat, true, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
  I.rpLdr = makePostPass(dev, gfx->ldrFormat, false, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);

  // ---- pipelines that do not depend on the presentation target ----------------------------------------------------
  const VkVertexInputBindingDescription bStatic{0, sizeof(StaticVertex), VK_VERTEX_INPUT_RATE_VERTEX};
  const VkVertexInputBindingDescription bSkin{0, sizeof(SkinVertex), VK_VERTEX_INPUT_RATE_VERTEX};
  const VkVertexInputBindingDescription bInst{1, sizeof(InstanceGPU), VK_VERTEX_INPUT_RATE_INSTANCE};
  auto sb = [](ShaderId id) { return shaderBlob(id); };
  auto base = [&](ShaderId vs, ShaderId fs, VkRenderPass rp, const char* name) {
    PipelineDesc d;
    d.vs = sb(vs).code;
    d.vsBytes = sb(vs).bytes;
    if (fs != ShaderId::COUNT) {
      d.fs = sb(fs).code;
      d.fsBytes = sb(fs).bytes;
    }
    d.layout = I.pipeLayout;
    d.renderPass = rp;
    d.name = name;
    return d;
  };
  {
    PipelineDesc d = base(ShaderId::static_vert, ShaderId::static_frag, I.rpMain, "static");
    d.bindings = {bStatic};
    d.attrs = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0},  {1, 0, VK_FORMAT_R8G8B8A8_SNORM, 12}, {2, 0, VK_FORMAT_R32G32_SFLOAT, 16},
               {3, 0, VK_FORMAT_R8G8B8A8_UNORM, 24},   {4, 0, VK_FORMAT_R8G8B8A8_UINT, 28}};
    d.depthTest = d.depthWrite = true;
    I.pStatic = gfx->createPipeline(d);
  }
  const std::vector<VkVertexInputAttributeDescription> skinAttrs = {
      {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}, {1, 0, VK_FORMAT_R8G8B8A8_SNORM, 12}, {2, 0, VK_FORMAT_R8G8B8A8_UNORM, 16},
      {3, 0, VK_FORMAT_R8G8B8A8_UINT, 20},   {4, 0, VK_FORMAT_R8G8B8A8_UNORM, 24},  {5, 0, VK_FORMAT_R8G8B8A8_UINT, 28},
      {6, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0}, {7, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 16}, {8, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 32},
      {9, 1, VK_FORMAT_R32G32B32A32_UINT, 48}};
  {
    PipelineDesc d = base(ShaderId::skinned_vert, ShaderId::skinned_frag, I.rpMain, "skinned");
    d.bindings = {bSkin, bInst};
    d.attrs = skinAttrs;
    d.depthTest = d.depthWrite = true;
    I.pSkinned = gfx->createPipeline(d);
  }
  {
    PipelineDesc d = base(ShaderId::fullscreen_vert, ShaderId::sky_frag, I.rpMain, "sky");
    d.cull = VK_CULL_MODE_NONE;
    d.depthTest = true;
    d.depthWrite = false;
    I.pSky = gfx->createPipeline(d);
  }
  {
    PipelineDesc d = base(ShaderId::shadow_static_vert, ShaderId::COUNT, I.rpShadow, "shadow_static");
    d.fs = nullptr;
    d.fsBytes = 0;
    d.bindings = {bStatic};
    d.attrs = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}};
    d.cull = VK_CULL_MODE_NONE;
    d.depthTest = d.depthWrite = true;
    d.depthOp = VK_COMPARE_OP_LESS_OR_EQUAL;
    d.depthBias = true;
    d.colorAttachments = 0;
    I.pShadowStatic = gfx->createPipeline(d);
    PipelineDesc e = d;
    e.vs = sb(ShaderId::shadow_skinned_vert).code;
    e.vsBytes = sb(ShaderId::shadow_skinned_vert).bytes;
    e.name = "shadow_skinned";
    e.bindings = {bSkin, bInst};
    e.attrs = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}, {3, 0, VK_FORMAT_R8G8B8A8_UINT, 20}, {4, 0, VK_FORMAT_R8G8B8A8_UNORM, 24},
               {6, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0}, {7, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 16}, {8, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 32},
               {9, 1, VK_FORMAT_R32G32B32A32_UINT, 48}};
    I.pShadowSkinned = gfx->createPipeline(e);
  }
  const VkVertexInputBindingDescription bPart{0, sizeof(ParticleGPU), VK_VERTEX_INPUT_RATE_INSTANCE};
  const std::vector<VkVertexInputAttributeDescription> partAttrs = {{0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0},
                                                                    {1, 0, VK_FORMAT_R8G8B8A8_UNORM, 16},
                                                                    {2, 0, VK_FORMAT_R32G32_SFLOAT, 20},
                                                                    {3, 0, VK_FORMAT_R32_UINT, 28}};
  {
    PipelineDesc d = base(ShaderId::particle_alpha_vert, ShaderId::particle_alpha_frag, I.rpMain, "particle_alpha");
    d.bindings = {bPart};
    d.attrs = partAttrs;
    d.cull = VK_CULL_MODE_NONE;
    d.depthTest = true;
    d.blend = BlendMode::Premultiplied;
    I.pParticleAlpha = gfx->createPipeline(d);
    PipelineDesc e = base(ShaderId::particle_add_vert, ShaderId::particle_add_frag, I.rpMain, "particle_add");
    e.bindings = {bPart};
    e.attrs = partAttrs;
    e.cull = VK_CULL_MODE_NONE;
    e.depthTest = true;
    e.blend = BlendMode::Additive;
    I.pParticleAdd = gfx->createPipeline(e);
  }
  {
    PipelineDesc d = base(ShaderId::line_vert, ShaderId::line_frag, I.rpMain, "lines");
    d.bindings = {{0, sizeof(LineGPU), VK_VERTEX_INPUT_RATE_INSTANCE}};
    d.attrs = {{0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 16}, {2, 0, VK_FORMAT_R8G8B8A8_UNORM, 28}};
    d.cull = VK_CULL_MODE_NONE;
    d.depthTest = true;
    d.blend = BlendMode::Premultiplied;
    I.pLines = gfx->createPipeline(d);
    PipelineDesc e = base(ShaderId::rain_vert, ShaderId::line_frag, I.rpMain, "rain");
    e.cull = VK_CULL_MODE_NONE;
    e.depthTest = true;
    e.blend = BlendMode::Premultiplied;
    I.pRain = gfx->createPipeline(e);
  }
  {
    PipelineDesc d = base(ShaderId::cone_vert, ShaderId::cone_frag, I.rpMain, "cone");
    d.bindings = {{0, 12, VK_VERTEX_INPUT_RATE_VERTEX}, bInst};
    d.attrs = {{0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0}, {6, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 0}, {7, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 16},
               {8, 1, VK_FORMAT_R32G32B32A32_SFLOAT, 32}, {9, 1, VK_FORMAT_R32G32B32A32_UINT, 48}};
    d.cull = VK_CULL_MODE_NONE;
    d.depthTest = true;
    d.blend = BlendMode::Additive;
    I.pCone = gfx->createPipeline(d);
  }
  {
    auto post = [&](ShaderId fs, VkRenderPass rp, const char* name, BlendMode bm) {
      PipelineDesc d = base(ShaderId::fullscreen_vert, fs, rp, name);
      d.cull = VK_CULL_MODE_NONE;
      d.blend = bm;
      return gfx->createPipeline(d);
    };
    I.pBloomDown = post(ShaderId::bloom_down_frag, I.rpHdr, "bloom_down", BlendMode::None);
    I.pBloomUp = post(ShaderId::bloom_up_frag, I.rpHdrLoad, "bloom_up", BlendMode::Additive);
    I.pDof = post(ShaderId::dof_frag, I.rpHdr, "dof", BlendMode::None);
    I.pComposite = post(ShaderId::composite_frag, I.rpLdr, "composite", BlendMode::None);
    I.pFxaa = post(ShaderId::fxaa_frag, I.rpLdr, "fxaa", BlendMode::None);
  }

  // ---- offscreen presentation pass (headless) ---------------------------------------------------------------------
  I.presentFormat = gfx->ldrFormat;
  I.rpPresentOff = [&]() {
    VkAttachmentDescription a = attachment(gfx->ldrFormat, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE, VK_IMAGE_LAYOUT_UNDEFINED,
                                           VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    VkSubpassDescription sp{};
    sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    sp.colorAttachmentCount = 1;
    sp.pColorAttachments = &ref;
    VkSubpassDependency deps[2];
    deps[0] = dep(VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT | VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT,
                  VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                  VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
    deps[1] = dep(0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT,
                  VK_ACCESS_TRANSFER_READ_BIT);
    VkRenderPassCreateInfo ci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
    ci.attachmentCount = 1;
    ci.pAttachments = &a;
    ci.subpassCount = 1;
    ci.pSubpasses = &sp;
    ci.dependencyCount = 2;
    ci.pDependencies = deps;
    VkRenderPass rp;
    VK_CHECK(vkCreateRenderPass(dev, &ci, nullptr, &rp));
    return rp;
  }();
  {
    auto mk = [&](VkRenderPass rp, VkPipeline* present, VkPipeline* ui) {
      PipelineDesc d = base(ShaderId::present_vert, ShaderId::present_frag, rp, "present");
      d.cull = VK_CULL_MODE_NONE;
      *present = gfx->createPipeline(d);
      PipelineDesc e = base(ShaderId::ui_vert, ShaderId::ui_frag, rp, "ui");
      e.bindings = {{0, sizeof(UiVertex), VK_VERTEX_INPUT_RATE_VERTEX}};
      e.attrs = {{0, 0, VK_FORMAT_R32G32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32_SFLOAT, 8}, {2, 0, VK_FORMAT_R8G8B8A8_UNORM, 16}};
      e.cull = VK_CULL_MODE_NONE;
      e.blend = BlendMode::Alpha;
      *ui = gfx->createPipeline(e);
    };
    mk(I.rpPresentOff, &I.pPresentOff, &I.pUiOff);
  }

  // ---- per frame resources ------------------------------------------------------------------------------------------
  const VkDeviceSize clusterBytes = (VkDeviceSize)I.gx * I.gy * I.gz * 33 * 4;
  for (u32 si = 0; si < kFramesInFlight; si++) {
    Slot& s = I.slots[si];
    VkCommandPoolCreateInfo pi{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    pi.queueFamilyIndex = gfx->queueFamily();
    VK_CHECK(vkCreateCommandPool(dev, &pi, nullptr, &s.pool));
    VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    ai.commandPool = s.pool;
    ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    ai.commandBufferCount = 1;
    VK_CHECK(vkAllocateCommandBuffers(dev, &ai, &s.cb));
    VK_CHECK(vkAllocateCommandBuffers(dev, &ai, &s.cbPresent));
    VkFenceCreateInfo fi{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    fi.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    VK_CHECK(vkCreateFence(dev, &fi, nullptr, &s.fence));
    VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VK_CHECK(vkCreateSemaphore(dev, &sci, nullptr, &s.acquireSem));
    VkQueryPoolCreateInfo qi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
    qi.queryType = VK_QUERY_TYPE_TIMESTAMP;
    qi.queryCount = kTimestampCount;
    VK_CHECK(vkCreateQueryPool(dev, &qi, nullptr, &s.queries));

    s.ubo = gfx->createBuffer(sizeof(FrameUBO), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT, MemUsage::Upload);
    s.lights = gfx->createBuffer((VkDeviceSize)kMaxLights * sizeof(LightGPU), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, MemUsage::Upload);
    s.cluster = gfx->createBuffer(clusterBytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, MemUsage::Upload);
    s.bones = gfx->createBuffer((VkDeviceSize)std::max(cfg.maxBones, 64u) * sizeof(Mat34), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, MemUsage::Upload);
    VkDeviceSize arena = (VkDeviceSize)(1 + kShadowCascades) * cfg.maxInstances * sizeof(InstanceGPU) + (VkDeviceSize)2 * cfg.maxParticles * sizeof(ParticleGPU) +
                         (VkDeviceSize)cfg.maxLines * sizeof(LineGPU) + (VkDeviceSize)cfg.maxCones * sizeof(InstanceGPU) +
                         (VkDeviceSize)cfg.maxUiVertices * sizeof(UiVertex) + 4096;
    s.arena = gfx->createBuffer(arena, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, MemUsage::Upload);
    std::memset(s.bones.mapped, 0, (size_t)s.bones.size);
    std::memset(s.cluster.mapped, 0, (size_t)s.cluster.size);

    // render targets
    const VkImageUsageFlags colorUse = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    s.shadow = gfx->createImage(cfg.shadowSize, cfg.shadowSize, gfx->shadowFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, 1,
                                kShadowCascades, VK_IMAGE_ASPECT_DEPTH_BIT);
    for (u32 c = 0; c < kShadowCascades; c++) {
      s.shadowLayerView[c] = gfx->createView(s.shadow, VK_IMAGE_VIEW_TYPE_2D, 0, 1, c, 1, VK_IMAGE_ASPECT_DEPTH_BIT);
      s.fbShadow[c] = makeFramebuffer(dev, I.rpShadow, &s.shadowLayerView[c], 1, cfg.shadowSize, cfg.shadowSize);
    }
    s.hdr = gfx->createImage(I.W, I.H, gfx->hdrFormat, colorUse, 1, 1);
    const bool hasStencil = gfx->depthFormat != VK_FORMAT_D32_SFLOAT;
    s.depth = gfx->createImage(I.W, I.H, gfx->depthFormat, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT, 1, 1,
                               VK_IMAGE_ASPECT_DEPTH_BIT);
    s.depthSampleView = s.depth.view;
    s.depthAttachView = hasStencil ? gfx->createView(s.depth, VK_IMAGE_VIEW_TYPE_2D, 0, 1, 0, 1, VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT) : s.depth.view;
    VkImageView mainViews[2] = {s.hdr.view, s.depthAttachView};
    s.fbMain = makeFramebuffer(dev, I.rpMain, mainViews, 2, I.W, I.H);
    for (int l = 0; l < I.bloomLevels; l++) {
      u32 bw = std::max(1u, I.W >> (l + 1)), bh = std::max(1u, I.H >> (l + 1));
      I.bloomW[l] = bw;
      I.bloomH[l] = bh;
      s.bloom[l] = gfx->createImage(bw, bh, gfx->hdrFormat, colorUse, 1, 1);
      s.fbBloom[l] = makeFramebuffer(dev, I.rpHdr, &s.bloom[l].view, 1, bw, bh);
    }
    s.dof = gfx->createImage(I.dofW, I.dofH, gfx->hdrFormat, colorUse, 1, 1);
    s.fbDof = makeFramebuffer(dev, I.rpHdr, &s.dof.view, 1, I.dofW, I.dofH);
    s.ldrA = gfx->createImage(I.W, I.H, gfx->ldrFormat, colorUse | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, 1, 1);
    s.ldrB = gfx->createImage(I.W, I.H, gfx->ldrFormat, colorUse | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, 1, 1);
    s.fbLdrA = makeFramebuffer(dev, I.rpLdr, &s.ldrA.view, 1, I.W, I.H);
    s.fbLdrB = makeFramebuffer(dev, I.rpLdr, &s.ldrB.view, 1, I.W, I.H);
    s.presentOff = gfx->createImage(cfg.offscreenPresentW, cfg.offscreenPresentH, gfx->ldrFormat,
                                    VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, 1, 1);
    s.fbPresentOff = makeFramebuffer(dev, I.rpPresentOff, &s.presentOff.view, 1, cfg.offscreenPresentW, cfg.offscreenPresentH);
  }
  presentW_ = cfg.offscreenPresentW;
  presentH_ = cfg.offscreenPresentH;

  // ---- built-in meshes / placeholders ---------------------------------------------------------------------------------
  {
    std::vector<float> v;
    std::vector<u32> idx;
    const int N = 24;
    v.insert(v.end(), {0.f, 0.f, 0.f});
    for (int i = 0; i < N; i++) {
      float a = (float)i / N * kTwoPi;
      v.insert(v.end(), {fcos(a), fsin(a), 1.f});
    }
    for (int i = 0; i < N; i++) {
      idx.push_back(0);
      idx.push_back(1 + (u32)((i + 1) % N));
      idx.push_back(1 + (u32)i);
    }
    I.vbCone = gfx->createBuffer(v.size() * 4, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, MemUsage::GpuOnly);
    I.ibCone = gfx->createBuffer(idx.size() * 4, VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, MemUsage::GpuOnly);
    gfx->uploadBuffer(I.vbCone, 0, v.data(), v.size() * 4);
    gfx->uploadBuffer(I.ibCone, 0, idx.data(), idx.size() * 4);
    I.coneIndexCount = (u32)idx.size();
  }
  {
    const u8 white[4] = {255, 255, 255, 255};
    const u8 whiteR[1] = {255};
    const u8 whiteRG[2] = {255, 0};
    I.texNoise = makeTexture(gfx, white, 1, 1, 4, VK_FORMAT_R8G8B8A8_UNORM, false);
    I.texParticles = makeTexture(gfx, white, 1, 1, 4, VK_FORMAT_R8G8B8A8_UNORM, false);
    I.texSign = makeTexture(gfx, whiteRG, 1, 1, 2, VK_FORMAT_R8G8_UNORM, false);
    I.texFont = makeTexture(gfx, whiteR, 1, 1, 1, VK_FORMAT_R8_UNORM, false);
  }
  (void)error;
  finishResources();
  OB_LOG("Renderer: %ux%u internal, shadow %u, %d bloom levels, cluster grid %ux%ux%u", I.W, I.H, cfg.shadowSize, I.bloomLevels, I.gx, I.gy, I.gz);
  return true;
}

void Renderer::setNoiseTexture(const u8* rgba, u32 w, u32 h) {
  Impl& I = *impl_;
  vkDeviceWaitIdle(I.dev);
  gfx_->destroyImage(I.texNoise);
  I.texNoise = makeTexture(gfx_, rgba, w, h, 4, VK_FORMAT_R8G8B8A8_UNORM, true);
  I.texturesReady = false;
}
void Renderer::setParticleAtlas(const u8* rgba, u32 w, u32 h) {
  Impl& I = *impl_;
  vkDeviceWaitIdle(I.dev);
  gfx_->destroyImage(I.texParticles);
  I.texParticles = makeTexture(gfx_, rgba, w, h, 4, VK_FORMAT_R8G8B8A8_UNORM, true);
  I.texturesReady = false;
}
void Renderer::setSignAtlas(const u8* rg8, u32 w, u32 h) {
  Impl& I = *impl_;
  vkDeviceWaitIdle(I.dev);
  gfx_->destroyImage(I.texSign);
  I.texSign = makeTexture(gfx_, rg8, w, h, 2, VK_FORMAT_R8G8_UNORM, true);
  I.texturesReady = false;
}
void Renderer::setFontAtlas(const u8* r8, u32 w, u32 h) {
  Impl& I = *impl_;
  vkDeviceWaitIdle(I.dev);
  gfx_->destroyImage(I.texFont);
  I.texFont = makeTexture(gfx_, r8, w, h, 1, VK_FORMAT_R8_UNORM, false);
  I.texturesReady = false;
}

void Renderer::finishResources() {
  Impl& I = *impl_;
  VkDevice dev = I.dev;
  const VkImageLayout ro = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
  for (u32 si = 0; si < kFramesInFlight; si++) {
    Slot& s = I.slots[si];
    if (!s.scene) s.scene = allocSet(gfx_, I.sceneLayout);
    writeBufferDescriptor(dev, s.scene, 0, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, s.ubo.buffer, sizeof(FrameUBO));
    writeBufferDescriptor(dev, s.scene, 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, s.lights.buffer, VK_WHOLE_SIZE);
    writeBufferDescriptor(dev, s.scene, 2, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, s.cluster.buffer, VK_WHOLE_SIZE);
    writeBufferDescriptor(dev, s.scene, 3, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, s.bones.buffer, VK_WHOLE_SIZE);
    writeImageDescriptor(dev, s.scene, 4, s.shadow.view, I.samShadow, ro);
    writeImageDescriptor(dev, s.scene, 5, I.texNoise.view, I.samRepeat, ro);
    writeImageDescriptor(dev, s.scene, 6, I.texSign.view, I.samAniso, ro);
    writeImageDescriptor(dev, s.scene, 7, I.texParticles.view, I.samAniso, ro);

    // post sets
    auto fill4 = [&](VkDescriptorSet set, VkImageView v0, VkSampler s0, VkImageView v1 = VK_NULL_HANDLE, VkSampler s1 = VK_NULL_HANDLE,
                     VkImageView v2 = VK_NULL_HANDLE, VkSampler s2 = VK_NULL_HANDLE, VkImageView v3 = VK_NULL_HANDLE, VkSampler s3 = VK_NULL_HANDLE,
                     VkImageLayout l1 = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL, VkImageLayout l3 = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL) {
      VkImageView vs[4] = {v0, v1 ? v1 : v0, v2 ? v2 : v0, v3 ? v3 : v0};
      VkSampler ss[4] = {s0, s1 ? s1 : s0, s2 ? s2 : s0, s3 ? s3 : s0};
      VkImageLayout ls[4] = {ro, l1, ro, l3};
      for (u32 b = 0; b < 4; b++) writeImageDescriptor(dev, set, b, vs[b], ss[b], ls[b]);
    };
    const VkImageLayout dro = VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    for (int l = 0; l < I.bloomLevels; l++) {
      if (!s.setBloomDown[l]) s.setBloomDown[l] = allocSet(gfx_, I.postLayout);
      VkImageView src = l == 0 ? s.hdr.view : s.bloom[l - 1].view;
      fill4(s.setBloomDown[l], src, I.samLinear);
      if (l + 1 < I.bloomLevels) {
        if (!s.setBloomUp[l]) s.setBloomUp[l] = allocSet(gfx_, I.postLayout);
        fill4(s.setBloomUp[l], s.bloom[l + 1].view, I.samLinear);
      }
    }
    if (!s.setDof) s.setDof = allocSet(gfx_, I.postLayout);
    fill4(s.setDof, s.hdr.view, I.samLinear, s.depthSampleView, I.samNearest, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, VK_NULL_HANDLE, dro);
    if (!s.setComposite) s.setComposite = allocSet(gfx_, I.postLayout);
    fill4(s.setComposite, s.hdr.view, I.samLinear, s.dof.view, I.samLinear, s.bloom[0].view, I.samLinear, s.depthSampleView, I.samNearest, ro, dro);
    if (!s.setFxaa) s.setFxaa = allocSet(gfx_, I.postLayout);
    fill4(s.setFxaa, s.ldrA.view, I.samLinear);
    if (!s.setPresent) s.setPresent = allocSet(gfx_, I.postLayout);
    fill4(s.setPresent, s.ldrB.view, I.samLinear);
  }
  if (!I.setFont) I.setFont = allocSet(gfx_, I.postLayout);
  for (u32 b = 0; b < 4; b++) writeImageDescriptor(dev, I.setFont, b, I.texFont.view, I.samLinear, ro);
  I.texturesReady = true;
}

// ------------------------------------------------------------------------------------------------------------------
u32 Renderer::addSkinnedMesh(const char* name, const SkinMeshData* lods, u32 lodCount, const float* lodDist, u32 boneCount) {
  MeshEntry e;
  e.name = name;
  e.lodCount = std::min(lodCount, 3u);
  e.boneCount = boneCount;
  AABB box;
  for (u32 l = 0; l < e.lodCount; l++) {
    e.lod[l].vertexOffset = (i32)pendingVerts_.size();
    e.lod[l].firstIndex = (u32)pendingIndices_.size();
    e.lod[l].indexCount = (u32)lods[l].indices.size();
    e.triangles[l] = e.lod[l].indexCount / 3;
    pendingVerts_.insert(pendingVerts_.end(), lods[l].verts.begin(), lods[l].verts.end());
    pendingIndices_.insert(pendingIndices_.end(), lods[l].indices.begin(), lods[l].indices.end());
    if (l == 0)
      for (auto& v : lods[l].verts) box.expand(Vec3(v.px, v.py, v.pz));
  }
  for (u32 l = e.lodCount; l < 3; l++) e.lod[l] = e.lod[e.lodCount - 1];
  for (u32 l = 0; l < 3; l++) e.lodDist[l] = lodDist ? lodDist[l] : 1e9f;
  e.lodDist[e.lodCount - 1] = 1e9f;
  if (box.valid()) {
    e.center = box.center();
    Vec3 ext = box.extent();
    e.radius = length(ext);
  }
  meshes_.push_back(e);
  return (u32)meshes_.size() - 1;
}

void Renderer::uploadSkinnedMeshes() {
  Impl& I = *impl_;
  if (pendingVerts_.empty()) return;
  gfx_->destroyBuffer(I.vbSkin);
  gfx_->destroyBuffer(I.ibSkin);
  I.vbSkin = gfx_->createBuffer(pendingVerts_.size() * sizeof(SkinVertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, MemUsage::GpuOnly);
  I.ibSkin = gfx_->createBuffer(pendingIndices_.size() * sizeof(u32), VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, MemUsage::GpuOnly);
  gfx_->uploadBuffer(I.vbSkin, 0, pendingVerts_.data(), pendingVerts_.size() * sizeof(SkinVertex));
  gfx_->uploadBuffer(I.ibSkin, 0, pendingIndices_.data(), pendingIndices_.size() * sizeof(u32));
  I.haveSkin = true;
  OB_LOG("Instanced meshes: %zu meshes, %zu vertices, %zu triangles", meshes_.size(), pendingVerts_.size(), pendingIndices_.size() / 3);
}

void Renderer::setStaticScene(const StaticSceneData& sd) {
  Impl& I = *impl_;
  gfx_->destroyBuffer(I.vbStatic);
  gfx_->destroyBuffer(I.ibStatic);
  I.vbStatic = gfx_->createBuffer(sd.verts.size() * sizeof(StaticVertex), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, MemUsage::GpuOnly);
  I.ibStatic = gfx_->createBuffer(sd.indices.size() * sizeof(u32), VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, MemUsage::GpuOnly);
  gfx_->uploadBuffer(I.vbStatic, 0, sd.verts.data(), sd.verts.size() * sizeof(StaticVertex));
  gfx_->uploadBuffer(I.ibStatic, 0, sd.indices.data(), sd.indices.size() * sizeof(u32));
  I.chunks = sd.chunks;
  I.haveStatic = true;
  OB_LOG("Static scene: %zu vertices, %zu triangles, %zu chunks", sd.verts.size(), sd.indices.size() / 3, sd.chunks.size());
}

// ------------------------------------------------------------------------------------------------------------------
bool Renderer::attachWindow(const NativeWindow& w, u32 windowW, u32 windowH, std::string* error) {
  Impl& I = *impl_;
  if (I.windowAttached) detachWindow();
  if (!gfx_->createSurface(w, error)) return false;
  if (!gfx_->createSwapchain(windowW, windowH, error)) {
    gfx_->destroySurface();
    return false;
  }
  I.nativeWindow = w;
  I.presentFormat = gfx_->swapchainFormat();
  I.swapIsSrgb = I.presentFormat == VK_FORMAT_B8G8R8A8_SRGB || I.presentFormat == VK_FORMAT_R8G8B8A8_SRGB;
  VkDevice dev = I.dev;
  // render pass for the swapchain
  VkAttachmentDescription a = attachment(I.presentFormat, VK_ATTACHMENT_LOAD_OP_CLEAR, VK_ATTACHMENT_STORE_OP_STORE, VK_IMAGE_LAYOUT_UNDEFINED,
                                         VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
  VkAttachmentReference ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
  VkSubpassDescription sp{};
  sp.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
  sp.colorAttachmentCount = 1;
  sp.pColorAttachments = &ref;
  VkSubpassDependency deps[2];
  deps[0] = dep(VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT);
  deps[1] = dep(0, VK_SUBPASS_EXTERNAL, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0);
  VkRenderPassCreateInfo ci{VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO};
  ci.attachmentCount = 1;
  ci.pAttachments = &a;
  ci.subpassCount = 1;
  ci.pSubpasses = &sp;
  ci.dependencyCount = 2;
  ci.pDependencies = deps;
  VK_CHECK(vkCreateRenderPass(dev, &ci, nullptr, &I.rpPresentSwap));
  auto base = [&](ShaderId vs, ShaderId fs, const char* name) {
    PipelineDesc d;
    d.vs = shaderBlob(vs).code;
    d.vsBytes = shaderBlob(vs).bytes;
    d.fs = shaderBlob(fs).code;
    d.fsBytes = shaderBlob(fs).bytes;
    d.layout = I.pipeLayout;
    d.renderPass = I.rpPresentSwap;
    d.cull = VK_CULL_MODE_NONE;
    d.name = name;
    return d;
  };
  I.pPresentSwap = gfx_->createPipeline(base(ShaderId::present_vert, ShaderId::present_frag, "present"));
  PipelineDesc e = base(ShaderId::ui_vert, ShaderId::ui_frag, "ui");
  e.bindings = {{0, sizeof(UiVertex), VK_VERTEX_INPUT_RATE_VERTEX}};
  e.attrs = {{0, 0, VK_FORMAT_R32G32_SFLOAT, 0}, {1, 0, VK_FORMAT_R32G32_SFLOAT, 8}, {2, 0, VK_FORMAT_R8G8B8A8_UNORM, 16}};
  e.blend = BlendMode::Alpha;
  I.pUiSwap = gfx_->createPipeline(e);

  VkExtent2D ext = gfx_->swapchainExtent();
  presentW_ = ext.width;
  presentH_ = ext.height;
  I.windowW = ext.width;
  I.windowH = ext.height;
  for (u32 i = 0; i < gfx_->swapchainImageCount(); i++) {
    VkImageView v = gfx_->swapchainView(i);
    I.swapFbs.push_back(makeFramebuffer(dev, I.rpPresentSwap, &v, 1, ext.width, ext.height));
    VkSemaphore sem;
    VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VK_CHECK(vkCreateSemaphore(dev, &sci, nullptr, &sem));
    I.renderDone.push_back(sem);
  }
  I.windowAttached = true;
  windowAttached_ = true;
  return true;
}

void Renderer::resizeWindow(u32 w, u32 h) {
  Impl& I = *impl_;
  if (!I.windowAttached) return;
  vkDeviceWaitIdle(I.dev);
  for (auto fb : I.swapFbs) vkDestroyFramebuffer(I.dev, fb, nullptr);
  I.swapFbs.clear();
  for (auto s : I.renderDone) vkDestroySemaphore(I.dev, s, nullptr);
  I.renderDone.clear();
  std::string err;
  if (!gfx_->createSwapchain(w, h, &err)) {
    OB_WARN("Swapchain re-creation failed: %s", err.c_str());
    I.windowAttached = false;
    windowAttached_ = false;
    return;
  }
  VkExtent2D ext = gfx_->swapchainExtent();
  presentW_ = ext.width;
  presentH_ = ext.height;
  I.windowW = ext.width;
  I.windowH = ext.height;
  for (u32 i = 0; i < gfx_->swapchainImageCount(); i++) {
    VkImageView v = gfx_->swapchainView(i);
    I.swapFbs.push_back(makeFramebuffer(I.dev, I.rpPresentSwap, &v, 1, ext.width, ext.height));
    VkSemaphore sem;
    VkSemaphoreCreateInfo sci{VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO};
    VK_CHECK(vkCreateSemaphore(I.dev, &sci, nullptr, &sem));
    I.renderDone.push_back(sem);
  }
}

void Renderer::detachWindow() {
  Impl& I = *impl_;
  if (!I.windowAttached && I.swapFbs.empty()) return;
  vkDeviceWaitIdle(I.dev);
  for (auto fb : I.swapFbs) vkDestroyFramebuffer(I.dev, fb, nullptr);
  I.swapFbs.clear();
  for (auto s : I.renderDone) vkDestroySemaphore(I.dev, s, nullptr);
  I.renderDone.clear();
  if (I.pPresentSwap) vkDestroyPipeline(I.dev, I.pPresentSwap, nullptr);
  if (I.pUiSwap) vkDestroyPipeline(I.dev, I.pUiSwap, nullptr);
  if (I.rpPresentSwap) vkDestroyRenderPass(I.dev, I.rpPresentSwap, nullptr);
  I.pPresentSwap = I.pUiSwap = VK_NULL_HANDLE;
  I.rpPresentSwap = VK_NULL_HANDLE;
  gfx_->destroySurface();
  I.windowAttached = false;
  windowAttached_ = false;
  presentW_ = cfg_.offscreenPresentW;
  presentH_ = cfg_.offscreenPresentH;
}

void Renderer::waitIdle() {
  if (impl_ && impl_->dev) vkDeviceWaitIdle(impl_->dev);
}

void Renderer::shutdown() {
  if (!impl_) return;
  Impl& I = *impl_;
  VkDevice dev = I.dev;
  vkDeviceWaitIdle(dev);
  detachWindow();
  for (auto& s : I.slots) {
    for (u32 c = 0; c < kShadowCascades; c++) {
      if (s.fbShadow[c]) vkDestroyFramebuffer(dev, s.fbShadow[c], nullptr);
      if (s.shadowLayerView[c]) vkDestroyImageView(dev, s.shadowLayerView[c], nullptr);
    }
    gfx_->destroyImage(s.shadow);
    if (s.fbMain) vkDestroyFramebuffer(dev, s.fbMain, nullptr);
    if (s.depthAttachView && s.depthAttachView != s.depth.view) vkDestroyImageView(dev, s.depthAttachView, nullptr);
    gfx_->destroyImage(s.hdr);
    gfx_->destroyImage(s.depth);
    for (int l = 0; l < I.bloomLevels; l++) {
      if (s.fbBloom[l]) vkDestroyFramebuffer(dev, s.fbBloom[l], nullptr);
      gfx_->destroyImage(s.bloom[l]);
    }
    if (s.fbDof) vkDestroyFramebuffer(dev, s.fbDof, nullptr);
    gfx_->destroyImage(s.dof);
    if (s.fbLdrA) vkDestroyFramebuffer(dev, s.fbLdrA, nullptr);
    if (s.fbLdrB) vkDestroyFramebuffer(dev, s.fbLdrB, nullptr);
    gfx_->destroyImage(s.ldrA);
    gfx_->destroyImage(s.ldrB);
    if (s.fbPresentOff) vkDestroyFramebuffer(dev, s.fbPresentOff, nullptr);
    gfx_->destroyImage(s.presentOff);
    gfx_->destroyBuffer(s.ubo);
    gfx_->destroyBuffer(s.lights);
    gfx_->destroyBuffer(s.cluster);
    gfx_->destroyBuffer(s.bones);
    gfx_->destroyBuffer(s.arena);
    if (s.queries) vkDestroyQueryPool(dev, s.queries, nullptr);
    if (s.fence) vkDestroyFence(dev, s.fence, nullptr);
    if (s.acquireSem) vkDestroySemaphore(dev, s.acquireSem, nullptr);
    if (s.pool) vkDestroyCommandPool(dev, s.pool, nullptr);
  }
  gfx_->destroyBuffer(I.vbSkin);
  gfx_->destroyBuffer(I.ibSkin);
  gfx_->destroyBuffer(I.vbStatic);
  gfx_->destroyBuffer(I.ibStatic);
  gfx_->destroyBuffer(I.vbCone);
  gfx_->destroyBuffer(I.ibCone);
  gfx_->destroyBuffer(I.readback);
  gfx_->destroyImage(I.texNoise);
  gfx_->destroyImage(I.texSign);
  gfx_->destroyImage(I.texParticles);
  gfx_->destroyImage(I.texFont);
  VkPipeline pipes[] = {I.pShadowStatic, I.pShadowSkinned, I.pSky, I.pStatic, I.pSkinned, I.pParticleAlpha, I.pParticleAdd, I.pLines, I.pRain, I.pCone,
                        I.pBloomDown, I.pBloomUp, I.pDof, I.pComposite, I.pFxaa, I.pPresentOff, I.pUiOff};
  for (VkPipeline p : pipes)
    if (p) vkDestroyPipeline(dev, p, nullptr);
  VkRenderPass rps[] = {I.rpShadow, I.rpMain, I.rpHdr, I.rpHdrLoad, I.rpLdr, I.rpPresentOff};
  for (VkRenderPass r : rps)
    if (r) vkDestroyRenderPass(dev, r, nullptr);
  VkSampler sams[] = {I.samLinear, I.samNearest, I.samShadow, I.samRepeat, I.samAniso, I.samAtlas};
  for (VkSampler s : sams)
    if (s) vkDestroySampler(dev, s, nullptr);
  if (I.pipeLayout) vkDestroyPipelineLayout(dev, I.pipeLayout, nullptr);
  if (I.sceneLayout) vkDestroyDescriptorSetLayout(dev, I.sceneLayout, nullptr);
  if (I.postLayout) vkDestroyDescriptorSetLayout(dev, I.postLayout, nullptr);
  delete impl_;
  impl_ = nullptr;
}

}  // namespace ob
