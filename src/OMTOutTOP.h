/*
 * OMTOutTOP.h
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


#ifndef __OMTOutTOP__
#define __OMTOutTOP__

#include <atomic>
#include <array>
#include <string>
#include <thread>

#include "libomt.h"

#include "CPlusPlus_Common.h"
#include "TOP_CPlusPlusBase.h"
#include "FrameQueue.h"

class OMTOutTOP : public TD::TOP_CPlusPlusBase
{
public:
    OMTOutTOP(const TD::OP_NodeInfo* info, TD::TOP_Context* context);
    ~OMTOutTOP() override;

    void getGeneralInfo(TD::TOP_GeneralInfo* ginfo, const TD::OP_Inputs* inputs, void* reserved1) override;
    void execute(TD::TOP_Output* output, const TD::OP_Inputs* inputs, void* reserved1) override;
    void setupParameters(TD::OP_ParameterManager* manager, void* reserved1) override;
    void getErrorString(TD::OP_String* error, void* reserved1) override;

private:
    std::string              error_;

    omt_send_t*              sender_   = nullptr;
    std::thread              send_thread_;
    std::atomic<bool>        running_{false};

    FrameQueue               frame_queue_;

	std::string              current_stream_name_;
	std::atomic<int>         current_fps_{60};
	std::atomic<OMTQuality>  current_quality_{OMTQuality_Default};

    bool manageSender(const TD::OP_Inputs* inputs);
    TD::OP_SmartRef<TD::OP_TOPDownloadResult> downloadFrame(const TD::OP_Inputs* inputs);
    void updatePreview(TD::TOP_Output* output, const TD::OP_SmartRef<TD::TOP_Buffer>& buf, const TD::TOP_UploadInfo& upload_info);
    void sendLoop();
};

#endif // __OMTOutTOP__
