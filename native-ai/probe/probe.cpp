#include <iostream>
#include <vector>
#include <onnxruntime_cxx_api.h>
#include <dml_provider_factory.h>

void InspectModel(Ort::Env& env, const wchar_t* path, bool tryDml) {
    std::wcout << L"=== MODEL: " << path << L" ===\n";
    Ort::SessionOptions opts;
    opts.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
    if (tryDml) {
        opts.DisableMemPattern();
        opts.SetExecutionMode(ExecutionMode::ORT_SEQUENTIAL);
        OrtApi const& ortApi = Ort::GetApi();
        const OrtDmlApi* dmlApi = nullptr;
        ortApi.GetExecutionProviderApi("DML", ORT_API_VERSION, reinterpret_cast<const void**>(&dmlApi));
        if (dmlApi) {
            OrtStatus* st = dmlApi->SessionOptionsAppendExecutionProvider_DML(opts, 0);
            if (st) {
                std::cout << "DML append error: " << ortApi.GetErrorMessage(st) << "\n";
                ortApi.ReleaseStatus(st);
            } else {
                std::cout << "DML provider enabled on adapter 0!\n";
            }
        }
    }
    Ort::Session sess(env, path, opts);
    Ort::AllocatorWithDefaultOptions alloc;
    for (size_t i = 0; i < sess.GetInputCount(); ++i) {
        auto name = sess.GetInputNameAllocated(i, alloc);
        auto info = sess.GetInputTypeInfo(i).GetTensorTypeAndShapeInfo();
        std::cout << "  IN[" << i << "] " << name.get() << " type=" << info.GetElementType() << " shape=[";
        for (auto d : info.GetShape()) std::cout << d << ",";
        std::cout << "]\n";
    }
    for (size_t i = 0; i < sess.GetOutputCount(); ++i) {
        auto name = sess.GetOutputNameAllocated(i, alloc);
        auto info = sess.GetOutputTypeInfo(i).GetTensorTypeAndShapeInfo();
        std::cout << "  OUT[" << i << "] " << name.get() << " type=" << info.GetElementType() << " shape=[";
        for (auto d : info.GetShape()) std::cout << d << ",";
        std::cout << "]\n";
    }
}

int main() {
    Ort::Env env(ORT_LOGGING_LEVEL_WARNING, "probe");
    InspectModel(env, L"c:\\Users\\samay\\OneDrive\\Desktop\\samcam\\.toolchain\\models\\selfie_segmentation.onnx", true);
    InspectModel(env, L"c:\\Users\\samay\\OneDrive\\Desktop\\samcam\\.toolchain\\models\\modnet_portrait_matting.onnx", true);
    InspectModel(env, L"c:\\Users\\samay\\OneDrive\\Desktop\\samcam\\.toolchain\\models\\face_detection_yunet.onnx", true);
    return 0;
}
