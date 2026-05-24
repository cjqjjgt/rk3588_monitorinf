from rknn.api import RKNN

rknn = RKNN(verbose=True)

rknn.config(
    mean_values=[[0, 0, 0]],
    std_values=[[255, 255, 255]],
    target_platform="rk3588",
    optimization_level=3
)

print("Loading ONNX model...")
rknn.load_onnx(model="./best.onnx")

print("Building model...")
rknn.build(
    do_quantization=True, 
    dataset="./dataset.txt"
)

print("Exporting RKNN model...")
rknn.export_rknn("./helmet_falling.rknn")

print("🎉 模型转换完成！生成 helmet_falling.rknn NPU加速模型")
rknn.release()
