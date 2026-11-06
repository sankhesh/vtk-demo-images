#ifndef BlogDeepStatistics_h
#define BlogDeepStatistics_h

#include <chrono>
#include <cstring>

inline std::array<std::uint32_t,4> DeepStatistics(
  vtkWebGPUConfiguration* config, vtkWebGPUDeepFramebuffer* deep)
{
  const char* source = R"(
struct Node { color:u32, depth:f32, cell:u32, prop:u32, composite:u32, process:u32, next:u32 };
@group(0) @binding(0) var<storage,read_write> counter:atomic<u32>;
@group(0) @binding(1) var<storage,read_write> heads:array<atomic<u32>>;
@group(0) @binding(2) var<storage,read> nodes:array<Node>;
@group(0) @binding(3) var<storage,read_write> stats:array<atomic<u32>>;
@compute @workgroup_size(64)
fn main(@builtin(global_invocation_id) id:vec3<u32>) {
  if (id.x == 0u) { atomicStore(&stats[0],atomicLoad(&counter)); }
  if (id.x >= arrayLength(&heads)) { return; }
  var node = atomicLoad(&heads[id.x]);
  var count = 0u;
  loop {
    if (node == 0xFFFFFFFFu || node >= arrayLength(&nodes) || count >= 4096u) { break; }
    count += 1u;
    node = nodes[node].next;
  }
  atomicMax(&stats[1],count);
  if (count > 16u) { atomicAdd(&stats[2],1u); }
  atomicAdd(&stats[3],count);
})";
  WGPUDevice device = config->GetDevice();
  WGPUShaderSourceWGSL wgsl = WGPU_SHADER_SOURCE_WGSL_INIT;
  wgsl.code = WGPUStringView{source,WGPU_STRLEN};
  WGPUShaderModuleDescriptor shaderDesc = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
  shaderDesc.nextInChain = &wgsl.chain;
  WGPUShaderModule shader = wgpuDeviceCreateShaderModule(device,&shaderDesc);
  WGPUComputePipelineDescriptor pipelineDesc = WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
  pipelineDesc.compute.module = shader;
  pipelineDesc.compute.entryPoint = WGPUStringView{"main",WGPU_STRLEN};
  WGPUComputePipeline pipeline = wgpuDeviceCreateComputePipeline(device,&pipelineDesc);
  WGPUBindGroupLayout layout = wgpuComputePipelineGetBindGroupLayout(pipeline,0);
  WGPUBuffer stats = config->CreateBuffer(16,WGPUBufferUsage_Storage|WGPUBufferUsage_CopySrc|
    WGPUBufferUsage_CopyDst,false,"Publication statistics");
  WGPUBuffer readback = config->CreateBuffer(16,WGPUBufferUsage_MapRead|WGPUBufferUsage_CopyDst,
    false,"Publication statistics readback");
  WGPUQueue queue = wgpuDeviceGetQueue(device);
  std::array<std::uint32_t,4> result{};
  wgpuQueueWriteBuffer(queue,stats,0,result.data(),16);
  WGPUBindGroupEntry entries[4];
  const WGPUBuffer buffers[] = {deep->GetFragmentCounterBuffer(),deep->GetHeadPointersBuffer(),
    deep->GetFragmentNodesBuffer(),stats};
  const std::uint64_t sizes[] = {4,4ull*deep->GetWidth()*deep->GetHeight(),
    28ull*deep->GetFragmentNodeCapacity(),16};
  for (unsigned i=0;i<4;++i)
  {
    entries[i] = WGPU_BIND_GROUP_ENTRY_INIT;
    entries[i].binding = i;
    entries[i].buffer = buffers[i];
    entries[i].size = sizes[i];
  }
  WGPUBindGroupDescriptor bindDesc = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
  bindDesc.layout = layout; bindDesc.entryCount = 4; bindDesc.entries = entries;
  WGPUBindGroup group = wgpuDeviceCreateBindGroup(device,&bindDesc);
  WGPUCommandEncoder encoder = wgpuDeviceCreateCommandEncoder(device,nullptr);
  WGPUComputePassEncoder pass = wgpuCommandEncoderBeginComputePass(encoder,nullptr);
  wgpuComputePassEncoderSetPipeline(pass,pipeline);
  wgpuComputePassEncoderSetBindGroup(pass,0,group,0,nullptr);
  wgpuComputePassEncoderDispatchWorkgroups(pass,(deep->GetWidth()*deep->GetHeight()+63)/64,1,1);
  wgpuComputePassEncoderEnd(pass);
  wgpuCommandEncoderCopyBufferToBuffer(encoder,stats,0,readback,0,16);
  WGPUCommandBuffer command = wgpuCommandEncoderFinish(encoder,nullptr);
  wgpuQueueSubmit(queue,1,&command);
  struct MapState { bool Done=false; bool Success=false; } state;
  WGPUBufferMapCallbackInfo mapInfo = WGPU_BUFFER_MAP_CALLBACK_INFO_INIT;
  mapInfo.mode = WGPUCallbackMode_AllowProcessEvents;
  mapInfo.userdata1 = &state;
  mapInfo.callback = [](WGPUMapAsyncStatus status,WGPUStringView,void* data,void*) {
    auto* state = static_cast<MapState*>(data);
    state->Success = status == WGPUMapAsyncStatus_Success; state->Done = true;
  };
  wgpuBufferMapAsync(readback,WGPUMapMode_Read,0,16,mapInfo);
  const auto start = std::chrono::steady_clock::now();
  while (!state.Done)
  {
    config->ProcessEvents();
    if (std::chrono::steady_clock::now()-start > std::chrono::seconds(20))
      throw std::runtime_error("Statistics readback timed out");
  }
  if (!state.Success) throw std::runtime_error("Statistics readback failed");
  std::memcpy(result.data(),wgpuBufferGetConstMappedRange(readback,0,16),16);
  wgpuBufferUnmap(readback);
  wgpuCommandBufferRelease(command); wgpuCommandEncoderRelease(encoder);
  wgpuComputePassEncoderRelease(pass); wgpuBindGroupRelease(group);
  wgpuBindGroupLayoutRelease(layout); wgpuComputePipelineRelease(pipeline);
  wgpuShaderModuleRelease(shader); wgpuBufferRelease(stats); wgpuBufferRelease(readback);
  wgpuQueueRelease(queue);
  return result;
}

#endif
