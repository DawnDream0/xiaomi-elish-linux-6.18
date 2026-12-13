package com.elish618.facesvc;

import org.opencv.core.Core;
import org.opencv.core.CvType;
import org.opencv.core.Mat;
import org.opencv.core.Size;
import org.opencv.imgproc.Imgproc;
import org.opencv.objdetect.FaceDetectorYN;
import org.opencv.objdetect.FaceRecognizerSF;

/** 普通前摄的本地 2D 比对。只向小米锁屏返回结果，不生成硬件认证令牌。 */
final class FaceBiometricEngine {
    static final int FEATURE_DIM = 128;
    private final FaceDetectorYN detector;
    private final FaceRecognizerSF recognizer;
    private final Mat yuv = new Mat();
    private final Mat color = new Mat();
    private final Mat upright = new Mat();
    private final Mat small = new Mat();
    private final Mat faces = new Mat();
    private final Mat aligned = new Mat();
    private final Mat gray = new Mat();
    private final Mat edges = new Mat();
    private final Mat thumb = new Mat();
    private final Mat vector = new Mat();

    static final class FrameResult {
        boolean ok;
        int hintCode;
        float[] descriptor;
        byte[] previewThumb16;
    }

    static FaceBiometricEngine load(String dir) {
        System.load(dir + "/libc++_shared.so");
        System.load(dir + "/libopencv_java4.so");
        Core.setNumThreads(2);
        return new FaceBiometricEngine(dir);
    }

    private FaceBiometricEngine(String dir) {
        detector = FaceDetectorYN.create(dir + "/yunet.onnx", "", new Size(320, 240), 0.80f, 0.3f, 500);
        recognizer = FaceRecognizerSF.create(dir + "/sface.onnx", "");
    }

    FrameResult analyze(byte[] nv21, int w, int h, int rotation) {
        yuv.create(h + h / 2, w, CvType.CV_8UC1);
        yuv.put(0, 0, nv21);
        Imgproc.cvtColor(yuv, color, Imgproc.COLOR_YUV2BGR_NV21);
        if (rotation == 0) return describe(color);
        Core.rotate(color, upright, rotation == 90 ? Core.ROTATE_90_CLOCKWISE
                : rotation == 180 ? Core.ROTATE_180 : Core.ROTATE_90_COUNTERCLOCKWISE);
        return describe(upright);
    }

    private static FrameResult reject(int hint) {
        FrameResult result = new FrameResult();
        result.hintCode = hint;
        return result;
    }

    // 半尺寸只用于定位，五点坐标映射回原图再对齐。框的置信度不能充当身份分数。
    private FrameResult describe(Mat frame) {
        Imgproc.resize(frame, small, new Size(), 0.5, 0.5, Imgproc.INTER_AREA);
        detector.setInputSize(small.size());
        detector.detect(small, faces);
        if (faces.empty()) return reject(FaceProtocol.ACQUIRED_NOT_FOUND);
        if (faces.rows() != 1) return reject(FaceProtocol.ACQUIRED_MULTI_FACES);
        float[] points = new float[15];
        faces.get(0, 0, points);
        for (int i = 0; i < 14; i++) points[i] *= 2;
        if (Math.hypot(points[4] - points[6], points[5] - points[7]) < 32)
            return reject(FaceProtocol.ACQUIRED_TOO_SMALL);
        if (points[0] < 0) return reject(FaceProtocol.ACQUIRED_OFFSET_LEFT);
        if (points[1] < 0) return reject(FaceProtocol.ACQUIRED_OFFSET_TOP);
        if (points[0] + points[2] > frame.cols()) return reject(FaceProtocol.ACQUIRED_OFFSET_RIGHT);
        if (points[1] + points[3] > frame.rows()) return reject(FaceProtocol.ACQUIRED_OFFSET_BOTTOM);
        faces.put(0, 0, points);
        recognizer.alignCrop(frame, faces, aligned);
        Imgproc.cvtColor(aligned, gray, Imgproc.COLOR_BGR2GRAY);
        double light = Core.mean(gray).val[0];
        if (light < 32) return reject(FaceProtocol.ACQUIRED_TOO_DARK);
        if (light > 225) return reject(FaceProtocol.ACQUIRED_TOO_BRIGHT);
        Imgproc.Laplacian(gray, edges, CvType.CV_16S);
        if (Core.norm(edges, Core.NORM_L2SQR) / gray.total() < 30)
            return reject(FaceProtocol.ACQUIRED_BLURRY);

        recognizer.feature(aligned, vector);
        if (vector.total() != FEATURE_DIM || !Core.checkRange(vector) || Core.norm(vector) == 0)
            return reject(FaceProtocol.ACQUIRED_BAD_QUALITY);
        Core.normalize(vector, vector);
        FrameResult result = new FrameResult();
        result.descriptor = new float[FEATURE_DIM];
        vector.get(0, 0, result.descriptor);
        Imgproc.resize(gray, thumb, new Size(16, 16), 0, 0, Imgproc.INTER_AREA);
        result.previewThumb16 = new byte[256];
        thumb.get(0, 0, result.previewThumb16);
        result.ok = true;
        return result;
    }

    static float cosineSimilarity(float[] a, float[] b) {
        float sum = 0;
        for (int i = 0; i < FEATURE_DIM; i++) sum += a[i] * b[i];
        return sum;
    }

    static float meanAbsDiff(byte[] a, byte[] b) {
        int s = 0;
        for (int i = 0; i < a.length; i++) s += Math.abs((a[i] & 255) - (b[i] & 255));
        return (float) s / a.length;
    }
}
