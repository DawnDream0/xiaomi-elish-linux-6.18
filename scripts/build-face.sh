#!/usr/bin/env bash
# 单独编译 2D 解锁服务，避免为了更新识别模型重建图形、触控或凭据服务。
set -euo pipefail
cd "$(dirname "$0")/.."
sdk=${ANDROID_HOME:-${ANDROID_SDK_ROOT:-$HOME/Library/Android/sdk}}
android="$sdk/platforms/android-36/android.jar"
dir=build/face
mkdir -p "$dir" build/graphics
zoo=https://media.githubusercontent.com/media/opencv/opencv_zoo/48b10fa505aeb51fbd127fc60a5c660040e823b7/models
asset() {
    local dest="$dir/$1"
    if [[ ! -f $dest ]]; then
        curl -fsSL --remove-on-error "$2" -o "$dest"
    fi
    printf '%s  %s\n' "$3" "$dest" | shasum -a 256 -c -
}
asset opencv.aar https://repo.maven.apache.org/maven2/org/opencv/opencv/4.12.0/opencv-4.12.0.aar \
    f71846a313388d9da667a59be1e921669fcf792d1ba264b3898253ca789bc3f0
asset yunet.onnx "$zoo/face_detection_yunet/face_detection_yunet_2023mar.onnx" \
    8f2383e4dd3cfbb4553ea8718107fc0423210dc964f9f4280604804ed2552fa4
asset sface.onnx "$zoo/face_recognition_sface/face_recognition_sface_2021dec.onnx" \
    0ba9fbfa01b5270c96627c4ef784da859931e02f04419c829e83484087c34e79
unzip -oqj "$dir/opencv.aar" 'jni/arm64*/*.so' classes.jar -d "$dir"
classes=$(mktemp -d "$dir/classes.XXXXXX")
trap 'rm -rf "$classes"' EXIT
javac --release 17 -Werror -encoding UTF-8 -classpath "$android:$dir/classes.jar" \
    -d "$classes" src/face/*.java
"$sdk/build-tools/36.0.0/d8" --min-api 35 --lib "$android" \
    --output build/graphics/elish618_facesvc.jar "$dir/classes.jar" "$classes"/com/elish618/facesvc/*.class
