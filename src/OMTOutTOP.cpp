/*
 * OMTOutTOP.cpp
 *
 * Copyright (c) 2025 mitsuki193
 *
 * This file is an original implementation and is licensed under the MIT License.
 *
 * This software depends on the TouchDesigner C++ SDK and Open Media Transport (OMT).
 * TouchDesigner and its SDK are proprietary software provided by Derivative Inc.
 * and are not redistributed with this project.
 *
 * Open Media Transport (OMT) is licensed under the MIT License.
 * See the LICENSE and LICENSE-OMT files for details.
 */



#include "OMTOutTOP.h"
#include <chrono>

OMTOutTOP::OMTOutTOP(const TD::OP_NodeInfo* info, TD::TOP_Context* context):
    frame_queue_(context),
    error_()
{

}

OMTOutTOP::~OMTOutTOP()
{
    running_ = false;

    if (send_thread_.joinable())
    {
        send_thread_.join();
    }

    if (sender_)
    {
        omt_send_destroy(sender_);
        sender_ = nullptr;
    }

}

void OMTOutTOP::getGeneralInfo(TD::TOP_GeneralInfo* ginfo, const TD::OP_Inputs* inputs, void* reserved1)
{
    ginfo->cookEveryFrame = true;
}

void OMTOutTOP::execute(TD::TOP_Output* output, const TD::OP_Inputs* inputs, void* reserved1)
{
    const bool sender_ready = manageSender(inputs);

    TD::OP_SmartRef<TD::OP_TOPDownloadResult> download_result = downloadFrame(inputs);

    if (!download_result)
    {
        return;
    }

    TD::OP_SmartRef<TD::TOP_Buffer> buf = frame_queue_.getBufferToUpdate(download_result->size, TD::TOP_BufferFlags::None);

    if (!buf)
    {
        return;
    }

    void* frame_data = download_result->getData();

    if (!frame_data)
    {
        frame_queue_.updateCancelled(&buf);
        return;
    }

    std::memcpy(buf->data, frame_data, download_result->size);

    TD::TOP_UploadInfo upload_info;
    upload_info.textureDesc = download_result->textureDesc;
    upload_info.firstPixel = TD::TOP_FirstPixel::TopLeft;
    upload_info.colorBufferIndex = 0;

    updatePreview(output, buf, upload_info);

    if (!sender_ready)
    {
        frame_queue_.updateCancelled(&buf);
        return;
    }

    BufferInfo info;
    info.buf = buf;
    info.uploadInfo = upload_info;
    frame_queue_.updateComplete(info);
}

void OMTOutTOP::setupParameters(TD::OP_ParameterManager* manager, void* reserved1)
{
    // Enable Streaming(ON/OFF toggle)
    {
        TD::OP_NumericParameter np;
        np.name = "Active";
        np.label = "Active";
        np.page = "OMT Out";
        np.defaultValues[0] = false;
        TD::OP_ParAppendResult res = manager->appendToggle(np);

        assert(res == TD::OP_ParAppendResult::Success);
    }
    // Set Stream Name
    {
        TD::OP_StringParameter sp;
        sp.name = "Streamname";
        sp.label = "Stream Name";
        sp.page = "OMT Out";
        sp.defaultValue = "TouchDesigner";
        TD::OP_ParAppendResult res = manager->appendString(sp);

        assert(res == TD::OP_ParAppendResult::Success);
    }
    // Set FPS
    {
        TD::OP_NumericParameter np;
        np.name = "Fps";
        np.label = "FPS";
        np.page = "OMT Out";
        np.defaultValues[0] = 60;
        np.minSliders[0] = 1;
        np.maxSliders[0] = 120;
        np.minValues[0] = 1;
        np.maxValues[0] = 120;
        np.clampMins[0] = true;
        np.clampMaxes[0] = true;
        TD::OP_ParAppendResult res = manager->appendInt(np);

        assert(res == TD::OP_ParAppendResult::Success);
    }
    // Set Quality
    {
        TD::OP_StringParameter sp;
        sp.name = "Quality";
        sp.label = "Quality";
        sp.page = "OMT Out";
        sp.defaultValue = "Medium";
        std::array<const char*, 3> Names =
        {
            "Low",
            "Medium",
            "High"
        };
        std::array<const char*, 3> Labels =
        {
            "Low",
            "Medium",
            "High"
        };
        TD::OP_ParAppendResult res = manager->appendMenu(sp, int(Names.size()), Names.data(), Labels.data());

        assert(res == TD::OP_ParAppendResult::Success);
    }
}

void OMTOutTOP::getErrorString(TD::OP_String* error, void*)
{
    error->setString(error_.c_str());
    error_.clear();
}

static OMTQuality toQuality(int index)
{
    switch (index)
    {
        case 0:
            return OMTQuality_Low;
        case 1:
            return OMTQuality_Medium;
        case 2:
            return OMTQuality_High;
        default:
            return OMTQuality_Default;
    }
}

static std::string getStreamName(const std::string& discovery)
{
    if (discovery.empty() || discovery.back() != ')')
        return "";

    size_t pos2 = discovery.rfind(')');
    size_t pos1 = discovery.rfind('(');

    if (pos1 == std::string::npos ||
        pos2 == std::string::npos ||
        pos2 <= pos1 + 1)
    {
        return "";
    }

    return discovery.substr(pos1 + 1, pos2 - pos1 - 1);
}

static bool checkStreamName(const std::string& stream_name_str)
{
    int count = 0;
    char** addrs = omt_discovery_getaddresses(&count);

    for (int i = 0; i < count; ++i)
    {
        if (getStreamName(addrs[i]) == stream_name_str)
        {
            return true;
        }
    }

    return false;
}

bool OMTOutTOP::manageSender(const TD::OP_Inputs* inputs)
{
    const bool active = inputs->getParInt("Active") != 0;

    std::string stream_name = inputs->getParString("Streamname");

    if (stream_name.empty())
    {
        stream_name = "TouchDesigner";
    }

    const int fps = inputs->getParInt("Fps");
    const int quality_index = inputs->getParInt("Quality");
    const OMTQuality quality = toQuality(quality_index);

    if (!active)
    {
        if (running_)
        {
            running_ = false;
            if (send_thread_.joinable())
            {
                send_thread_.join();
            }
        }

        if (sender_)
        {
            omt_send_destroy(sender_);
            sender_ = nullptr;
        }

        return false;
    }

    const bool sender_missing   = (sender_ == nullptr);
    const bool name_changed     = (current_stream_name_ != stream_name);
    const bool quality_changed  = (current_quality_.load(std::memory_order_relaxed) != quality);
    const bool fps_changed      = (current_fps_.load(std::memory_order_relaxed) != fps);

    if (!sender_missing && !name_changed && !quality_changed && !fps_changed)
    {
        return true;
    }

    if (running_)
    {
        running_ = false;
        if (send_thread_.joinable())
        {
            send_thread_.join();
        }
    }

    if (sender_)
    {
        omt_send_destroy(sender_);
        sender_ = nullptr;
    }

    if (checkStreamName(stream_name))
    {
        error_ = "Unable to create OMT sender for specified name.";
        return false;
    }

    sender_ = omt_send_create(stream_name.c_str(), quality);

    if (!sender_)
    {
        error_ = "Failed to create OMT sender.";
        return false;
    }

    current_stream_name_ = stream_name;
    current_quality_.store(quality, std::memory_order_relaxed);
    current_fps_.store(fps, std::memory_order_relaxed);

    running_ = true;
    send_thread_ = std::thread(&OMTOutTOP::sendLoop, this);

    return true;
}

TD::OP_SmartRef<TD::OP_TOPDownloadResult> OMTOutTOP::downloadFrame(const TD::OP_Inputs* inputs)
{
    if (inputs->getNumInputs() == 0)
    {
        return TD::OP_SmartRef<TD::OP_TOPDownloadResult>();
    }

    const TD::OP_TOPInput* top_input = inputs->getInputTOP(0);

    if (!top_input)
    {
        return TD::OP_SmartRef<TD::OP_TOPDownloadResult>();
    }

    TD::OP_TOPInputDownloadOptions download_options;
    download_options.pixelFormat = TD::OP_PixelFormat::BGRA8Fixed;
    download_options.verticalFlip = true;
    TD::OP_SmartRef<TD::OP_TOPDownloadResult> download_result = top_input->downloadTexture(download_options, nullptr);

    return download_result;
}

void OMTOutTOP::updatePreview(TD::TOP_Output* output, const TD::OP_SmartRef<TD::TOP_Buffer>& buf, const TD::TOP_UploadInfo& upload_info)
{
    if (!buf)
    {
        return;
    }

    TD::OP_SmartRef<TD::TOP_Buffer> preview_buf = buf;
    output->uploadBuffer(&preview_buf, upload_info, nullptr);
}

void OMTOutTOP::sendLoop()
{
    while (running_)
    {
        BufferInfo buf_info = frame_queue_.getBufferToUpload();

        if (!buf_info.buf)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
            continue;
        }

        if (!sender_)
        {
            buf_info.buf.release();
            continue;
        }

        OMTMediaFrame video_frame = {};
        video_frame.Type = OMTFrameType_Video;

        video_frame.Width  = buf_info.uploadInfo.textureDesc.width;
        video_frame.Height = buf_info.uploadInfo.textureDesc.height;

        video_frame.Codec = OMTCodec_BGRA;

        video_frame.Timestamp = -1;

        video_frame.ColorSpace = OMTColorSpace_BT709;
        video_frame.Flags = OMTVideoFlags_None;

        video_frame.Stride = video_frame.Width * 4;
        video_frame.DataLength= video_frame.Stride * video_frame.Height;

        video_frame.Data = buf_info.buf->data;

        const int fps_snapshot = current_fps_.load(std::memory_order_relaxed);

        video_frame.FrameRateN = fps_snapshot * 1000;
        video_frame.FrameRateD = 1000;

        video_frame.FrameMetadata = NULL;
        video_frame.FrameMetadataLength = 0;

        omt_send(sender_, &video_frame);

        buf_info.buf.release();
    }
}

extern "C"
{

DLLEXPORT
void
FillTOPPluginInfo(TD::TOP_PluginInfo* info)
{
    if (!info->setAPIVersion(TD::TOPCPlusPlusAPIVersion))
        return;

    info->executeMode = TD::TOP_ExecuteMode::CPUMem;

    info->customOPInfo.opType->setString("Omtouttop");
    info->customOPInfo.opLabel->setString("OMT Out");
    info->customOPInfo.opIcon->setString("OMO");

    info->customOPInfo.authorName->setString("mitsuki193");
    info->customOPInfo.authorEmail->setString("email@email.com");

    info->customOPInfo.minInputs = 1;
    info->customOPInfo.maxInputs = 1;
}

DLLEXPORT
TD::TOP_CPlusPlusBase*
CreateTOPInstance(const TD::OP_NodeInfo* info, TD::TOP_Context* context)
{
    return new OMTOutTOP(info, context);
}

DLLEXPORT
void
DestroyTOPInstance(TD::TOP_CPlusPlusBase* instance, TD::TOP_Context* context)
{
    delete (OMTOutTOP*)instance;
}

};
