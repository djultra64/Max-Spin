// Offscreen authoring renderer. Own work by djultra64.
// Consumes the private stream from prepare.py, never external player packages.
#include <vulkan/vulkan.hpp>
#include <cstdio>
#include <iostream>
#include <fstream>
#include <vector>
#include <array>
#include <stdexcept>
using namespace vk;

static uint32_t number() {
    uint32_t n;
    if (fread(&n, 4, 1, stdin) != 1) throw std::runtime_error("truncated stream");
    return n;
}
static void readBytes(void *out, size_t bytes) {
    if (fread(out, 1, bytes, stdin) != bytes) throw std::runtime_error("short buffer");
}
int main(int argc, char **argv) try {
    if (argc!=3) throw std::runtime_error("expected vertex and fragment SPIR-V");
    auto instance = createInstanceUnique({});
    PhysicalDevice gpu;
    for (auto adapter : instance->enumeratePhysicalDevices()) {
        auto info = adapter.getProperties();
        if (info.deviceType == PhysicalDeviceType::eIntegratedGpu ||
            info.deviceType == PhysicalDeviceType::eDiscreteGpu) {
            gpu = adapter;
            std::cerr << "Portrait Vulkan GPU " << info.deviceName.data() << " "
                      << std::hex << info.vendorID << ":" << info.deviceID << std::dec << "\n";
            break;
        }
    }
    if (!gpu) throw std::runtime_error("hardware Vulkan device required");
    uint32_t family=0;
    auto queues=gpu.getQueueFamilyProperties();
    while (!(queues.at(family).queueFlags & QueueFlagBits::eGraphics)) ++family;
    float priority=1;
    DeviceQueueCreateInfo queueInfo({},family,1,&priority);
    auto device=gpu.createDeviceUnique(DeviceCreateInfo({},1,&queueInfo));
    auto d=*device;
    auto queue=d.getQueue(family,0);
    // All allocations outlive their bound buffers and images.
    std::vector<UniqueDeviceMemory> memory;
    auto allocate=[&](MemoryRequirements req,MemoryPropertyFlags flags){
        auto props=gpu.getMemoryProperties();
        for (uint32_t i=0;i<props.memoryTypeCount;i++) {
            if ((req.memoryTypeBits & (1u<<i)) &&
                (props.memoryTypes[i].propertyFlags & flags)==flags) {
                memory.emplace_back(d.allocateMemoryUnique({req.size,i}));
                return *memory.back();
            }
        }
        throw std::runtime_error("no compatible memory");
    };
    auto buffer=[&](DeviceSize bytes,BufferUsageFlags use,void *&ptr) {
        auto b=d.createBufferUnique({{},bytes,use});
        auto mem=allocate(d.getBufferMemoryRequirements(*b),MemoryPropertyFlagBits::eHostVisible|
                          MemoryPropertyFlagBits::eHostCoherent);
        d.bindBufferMemory(*b,mem,0);
        ptr=d.mapMemory(mem,0,bytes);
        return b;
    };
    using I=ImageUsageFlagBits;
    using L=ImageLayout;
    using P=PipelineStageFlagBits;
    using A=AccessFlagBits;
    const Format rgba=Format::eR8G8B8A8Unorm, depth=Format::eD32Sfloat;
    const auto one=SampleCountFlagBits::e1;
    const auto rgb=ImageAspectFlagBits::eColor;
    constexpr uint32_t edge=2048, size=1024;
    auto image=[&](uint32_t w,Format f,ImageUsageFlags use) {
        auto img=d.createImageUnique({{},ImageType::e2D,f,{w,w,1},1,1,one,ImageTiling::eOptimal,use});
        d.bindImageMemory(*img,allocate(d.getImageMemoryRequirements(*img),MemoryPropertyFlagBits::eDeviceLocal),0);
        return img;
    };
    auto view=[&](Image i,Format f) {
        return d.createImageViewUnique({{},i,ImageViewType::e2D,f,{},
                                      {f==depth?ImageAspectFlagBits::eDepth:rgb,0,1,0,1}});
    };
    auto target=image(size,rgba,I::eColorAttachment|I::eTransferSrc);
    auto z=image(size,depth,I::eDepthStencilAttachment);
    auto atlas=image(edge,rgba,I::eTransferDst|I::eSampled);
    auto colorView=view(*target,rgba),depthView=view(*z,depth),textureView=view(*atlas,rgba);
    void *upload,*download,*vertices;
    auto staging=buffer(edge*edge*4,BufferUsageFlagBits::eTransferSrc,upload);
    auto output=buffer(size*size*4,BufferUsageFlagBits::eTransferDst,download);
    auto vertexBuffer=buffer(32*200000,BufferUsageFlagBits::eVertexBuffer,vertices);
    AttachmentDescription att[2];
    att[0].setFormat(rgba).setSamples(one).setLoadOp(AttachmentLoadOp::eClear)
        .setStoreOp(AttachmentStoreOp::eStore).setFinalLayout(L::eTransferSrcOptimal);
    att[1].setFormat(depth).setSamples(one).setLoadOp(AttachmentLoadOp::eClear)
        .setStoreOp(AttachmentStoreOp::eDontCare).setFinalLayout(L::eDepthStencilAttachmentOptimal);
    AttachmentReference colorRef(0,L::eColorAttachmentOptimal),depthRef(1,L::eDepthStencilAttachmentOptimal);
    SubpassDescription sub({},PipelineBindPoint::eGraphics,0,nullptr,1,&colorRef,nullptr,&depthRef);
    SubpassDependency dep(0,VK_SUBPASS_EXTERNAL,P::eColorAttachmentOutput,P::eTransfer,
                          A::eColorAttachmentWrite,A::eTransferRead);
    auto pass=d.createRenderPassUnique({{},2,att,1,&sub,1,&dep});
    ImageView views[]={*colorView,*depthView};
    auto frame=d.createFramebufferUnique({{},*pass,2,views,size,size,1});
    const auto type=DescriptorType::eCombinedImageSampler;
    DescriptorSetLayoutBinding binding(0,type,1,ShaderStageFlagBits::eFragment);
    auto layout=d.createDescriptorSetLayoutUnique({{},1,&binding});
    DescriptorPoolSize poolSize(type,1);
    auto pool=d.createDescriptorPoolUnique({{},1,1,&poolSize});
    auto set=d.allocateDescriptorSets({*pool,1,&*layout})[0];
    auto sampler=d.createSamplerUnique(SamplerCreateInfo({},Filter::eLinear,Filter::eLinear));
    DescriptorImageInfo info(*sampler,*textureView,L::eShaderReadOnlyOptimal);
    WriteDescriptorSet write(set,0,0,1,type,&info);
    d.updateDescriptorSets(write,{});
    auto stages=ShaderStageFlagBits::eVertex|ShaderStageFlagBits::eFragment;
    PushConstantRange range(stages,0,32);
    auto pl=d.createPipelineLayoutUnique({{},1,&*layout,1,&range});
    auto shader=[&](const char *path) {
        std::ifstream file(path,std::ios::binary|std::ios::ate);
        auto length=file.tellg();
        if (length<=0 || length%4) throw std::runtime_error("invalid shader");
        std::vector<uint32_t> words(length/4);
        file.seekg(0);
        file.read(reinterpret_cast<char*>(words.data()),length);
        return d.createShaderModuleUnique({{},size_t(length),words.data()});
    };
    auto vs=shader(argv[1]),fs=shader(argv[2]);
    PipelineShaderStageCreateInfo modules[]={{ {},ShaderStageFlagBits::eVertex,*vs,"main"},
                                             { {},ShaderStageFlagBits::eFragment,*fs,"main"}};
    VertexInputBindingDescription vb(0,32,VertexInputRate::eVertex);
    VertexInputAttributeDescription va[]={{0,0,Format::eR32G32B32Sfloat,0},
        {1,0,Format::eR32G32B32Sfloat,12},{2,0,Format::eR32G32Sfloat,24}};
    PipelineVertexInputStateCreateInfo vi({},1,&vb,3,va);
    PipelineInputAssemblyStateCreateInfo ia({},PrimitiveTopology::eTriangleStrip);
    Viewport vp(0,0,size,size,0,1);
    Rect2D sc({0,0},{size,size});
    PipelineViewportStateCreateInfo viewport({},1,&vp,1,&sc);
    PipelineRasterizationStateCreateInfo raster;
    raster.setLineWidth(1);
    PipelineMultisampleStateCreateInfo ms;
    PipelineDepthStencilStateCreateInfo ds({},true,true,CompareOp::eLess);
    PipelineColorBlendAttachmentState noBlend;
    noBlend.colorWriteMask=ColorComponentFlagBits::eR|ColorComponentFlagBits::eG|
                           ColorComponentFlagBits::eB|ColorComponentFlagBits::eA;
    PipelineColorBlendStateCreateInfo blend({},false,LogicOp::eCopy,1,&noBlend);
    auto pipeline=d.createGraphicsPipelineUnique({},{{},2,modules,&vi,&ia,nullptr,&viewport,
        &raster,&ms,&ds,&blend,nullptr,*pl,*pass}).value;
    auto cmdPool=d.createCommandPoolUnique({CommandPoolCreateFlagBits::eResetCommandBuffer,family});
    auto c=d.allocateCommandBuffers({*cmdPool,CommandBufferLevel::ePrimary,1})[0];
    auto submit=[&]() {
        c.end();
        queue.submit(SubmitInfo(0,nullptr,nullptr,1,&c));
        queue.waitIdle();
    };
    BufferImageCopy copy(0,0,0,{rgb,0,0,1},{0,0,0},{edge,edge,1});
    ClearValue clears[]={ClearColorValue(std::array<float,4>{0,0,0,0}),ClearDepthStencilValue(1,0)};
    for (uint32_t batches=number();batches;--batches) {
        readBytes(upload,edge*edge*4);
        c.begin(CommandBufferBeginInfo{});
        ImageMemoryBarrier barrier({},A::eTransferWrite,L::eUndefined,L::eTransferDstOptimal,
            VK_QUEUE_FAMILY_IGNORED,VK_QUEUE_FAMILY_IGNORED,*atlas,{rgb,0,1,0,1});
        c.pipelineBarrier(P::eTopOfPipe,P::eTransfer,{},nullptr,nullptr,barrier);
        copy.imageExtent=Extent3D(edge,edge,1);
        c.copyBufferToImage(*staging,*atlas,L::eTransferDstOptimal,copy);
        barrier.setOldLayout(L::eTransferDstOptimal).setNewLayout(L::eShaderReadOnlyOptimal)
               .setSrcAccessMask(A::eTransferWrite).setDstAccessMask(A::eShaderRead);
        c.pipelineBarrier(P::eTransfer,P::eFragmentShader,{},nullptr,nullptr,barrier);
        submit();
        for (uint32_t poses=number();poses;--poses) {
            c.begin(CommandBufferBeginInfo{});
            c.beginRenderPass({*pass,*frame,sc,2,clears},SubpassContents::eInline);
            c.bindPipeline(PipelineBindPoint::eGraphics,*pipeline);
            c.bindDescriptorSets(PipelineBindPoint::eGraphics,*pl,0,set,{});
            c.bindVertexBuffers(0,*vertexBuffer,DeviceSize(0));
            uint32_t first=0;
            float params[8];
            readBytes(params+4,16);
            for (uint32_t draws=number();draws;--draws) {
                uint32_t count=number();
                if (count>200000-first) throw std::runtime_error("vertex limit");
                readBytes(params,16);
                readBytes(static_cast<char*>(vertices)+32*first,32*count);
                c.pushConstants(*pl,stages,0,32,params);
                c.draw(count,1,first,0);
                first+=count;
            }
            c.endRenderPass();
            copy.imageExtent=Extent3D(size,size,1);
            c.copyImageToBuffer(*target,L::eTransferSrcOptimal,*output,copy);
            submit();
            if (fwrite(download,size*size*4,1,stdout)!=1 || fflush(stdout)) return 1;
        }
    }
    return 0;
} catch (const std::exception& e) {
    std::cerr << e.what() << '\n';
    return 1;
}
