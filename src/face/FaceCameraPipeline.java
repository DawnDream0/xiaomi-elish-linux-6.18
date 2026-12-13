package com.elish618.facesvc;

import android.content.Context;
import android.graphics.ImageFormat;
import android.hardware.camera2.CameraCaptureSession;
import android.hardware.camera2.CameraCharacteristics;
import android.hardware.camera2.CameraDevice;
import android.hardware.camera2.CameraManager;
import android.hardware.camera2.CaptureRequest;
import android.hardware.camera2.params.OutputConfiguration;
import android.hardware.camera2.params.SessionConfiguration;
import android.media.Image;
import android.media.ImageReader;
import android.os.Handler;
import android.os.HandlerThread;
import android.os.SystemClock;
import android.util.Log;
import android.view.Surface;

import java.nio.ByteBuffer;
import java.util.ArrayList;
import java.util.List;

/** Camera2 同时向设置页输出预览，并向识别线程提供 NV21 帧。 */
final class FaceCameraPipeline {
    static final int CAM_WIDTH = 640;
    static final int CAM_HEIGHT = 480;

    interface Callback {
        void onPreviewConfigured(int seq);
        void onCameraFrame(int seq, byte[] nv21, int width, int height);
        void onCameraError(int seq);
    }

    private final CameraManager mCameraManager;
    private final Handler mWorkerHandler;
    private final Callback mCallback;
    private final HandlerThread mCameraThread;
    private final Handler mCameraHandler;

    private String mFrontCameraId = "1";
    private int mSensorOrientation = 270;

    private CameraDevice mCameraDevice;
    private CameraCaptureSession mCaptureSession;
    private ImageReader mImageReader;

    private volatile int mActiveSeq;
    private volatile long mMinFrameIntervalMs = 80L;
    private volatile boolean mFrameBusy;
    private volatile long mLastDispatchMs;

    // 识别线程取用缓冲区期间，采集线程丢弃新帧。
    private final byte[] mNv21 = new byte[CAM_WIDTH * CAM_HEIGHT * 3 / 2];

    FaceCameraPipeline(Context context, Handler workerHandler, Callback callback) {
        mCameraManager = context.getSystemService(CameraManager.class);
        mWorkerHandler = workerHandler;
        mCallback = callback;
        mCameraThread = new HandlerThread("elish_face_cam");
        mCameraThread.start();
        mCameraHandler = new Handler(mCameraThread.getLooper());
        probeFrontCamera();
    }

    int getSensorOrientation() {
        return mSensorOrientation;
    }

    void probeFrontCamera() {
        if (mCameraManager == null) return;
        try {
            for (String id : mCameraManager.getCameraIdList()) {
                CameraCharacteristics cc = mCameraManager.getCameraCharacteristics(id);
                Integer facing = cc.get(CameraCharacteristics.LENS_FACING);
                if (facing != null && facing == CameraCharacteristics.LENS_FACING_FRONT) {
                    mFrontCameraId = id;
                    Integer orient = cc.get(CameraCharacteristics.SENSOR_ORIENTATION);
                    if (orient != null) mSensorOrientation = orient;
                    return;
                }
            }
        } catch (Throwable t) {
            Log.w(FaceProtocol.TAG, "probeFrontCamera fallback to id=1: " + t.getMessage());
        }
    }

    void start(final int seq, final Surface previewSurface, final long minIntervalMs) {
        stop();
        probeFrontCamera();
        mActiveSeq = seq;
        mMinFrameIntervalMs = minIntervalMs;
        mFrameBusy = false;
        mLastDispatchMs = 0L;

        if (mCameraManager == null) {
            mCallback.onCameraError(seq);
            return;
        }

        mImageReader = ImageReader.newInstance(CAM_WIDTH, CAM_HEIGHT, ImageFormat.YUV_420_888, 3);
        mImageReader.setOnImageAvailableListener(reader -> {
            Image img = null;
            try {
                img = reader.acquireLatestImage();
                if (img == null) return;
                long now = SystemClock.uptimeMillis();
                if (mFrameBusy || seq != mActiveSeq || (now - mLastDispatchMs) < mMinFrameIntervalMs) {
                    img.close();
                    return;
                }
                final int w = img.getWidth();
                final int h = img.getHeight();
                copyNv21(img, w, h);
                img.close();
                img = null;
                mFrameBusy = true;
                mLastDispatchMs = now;
                mWorkerHandler.post(() -> {
                    try {
                        mCallback.onCameraFrame(seq, mNv21, w, h);
                    } finally {
                        mFrameBusy = false;
                    }
                });
            } catch (Throwable t) {
                if (img != null) {
                    try { img.close(); } catch (Throwable ignored) {}
                }
                mFrameBusy = false;
            }
        }, mCameraHandler);

        try {
            mCameraManager.openCamera(mFrontCameraId, new CameraDevice.StateCallback() {
                @Override
                public void onOpened(CameraDevice camera) {
                    mWorkerHandler.post(() -> {
                        if (seq != mActiveSeq) {
                            camera.close();
                            return;
                        }
                        mCameraDevice = camera;
                        configureSession(seq, previewSurface, true);
                    });
                }

                @Override
                public void onDisconnected(CameraDevice camera) {
                    camera.close();
                    mWorkerHandler.post(() -> {
                        if (seq == mActiveSeq) mCallback.onCameraError(seq);
                    });
                }

                @Override
                public void onError(CameraDevice camera, int error) {
                    camera.close();
                    Log.e(FaceProtocol.TAG, "CameraDevice onError=" + error);
                    mWorkerHandler.post(() -> {
                        if (seq == mActiveSeq) mCallback.onCameraError(seq);
                    });
                }
            }, mCameraHandler);
        } catch (Throwable t) {
            Log.e(FaceProtocol.TAG, "openCamera(" + mFrontCameraId + ") failed", t);
            mCallback.onCameraError(seq);
        }
    }

    void stop() {
        mActiveSeq = -1;
        mFrameBusy = false;
        if (mCaptureSession != null) {
            try { mCaptureSession.stopRepeating(); } catch (Throwable ignored) {}
            try { mCaptureSession.close(); } catch (Throwable ignored) {}
            mCaptureSession = null;
        }
        if (mCameraDevice != null) {
            try { mCameraDevice.close(); } catch (Throwable ignored) {}
            mCameraDevice = null;
        }
        if (mImageReader != null) {
            try { mImageReader.close(); } catch (Throwable ignored) {}
            mImageReader = null;
        }
    }

    private void configureSession(final int seq, final Surface previewSurface, final boolean tryDual) {
        if (mCameraDevice == null || mImageReader == null) return;
        final List<Surface> outputs = new ArrayList<>(2);
        final boolean useDual = tryDual && previewSurface != null && previewSurface.isValid();
        if (useDual) {
            outputs.add(previewSurface);
        }
        outputs.add(mImageReader.getSurface());

        try {
            List<OutputConfiguration> targets = new ArrayList<>(outputs.size());
            for (Surface surface : outputs) targets.add(new OutputConfiguration(surface));
            CameraCaptureSession.StateCallback callback = new CameraCaptureSession.StateCallback() {
                @Override
                public void onConfigured(CameraCaptureSession session) {
                    mWorkerHandler.post(() -> {
                        if (seq != mActiveSeq || mCameraDevice == null) {
                            try { session.close(); } catch (Throwable ignored) {}
                            return;
                        }
                        mCaptureSession = session;
                        try {
                            CaptureRequest.Builder req = mCameraDevice.createCaptureRequest(
                                    CameraDevice.TEMPLATE_PREVIEW);
                            for (Surface s : outputs) req.addTarget(s);
                            req.set(CaptureRequest.CONTROL_MODE, CaptureRequest.CONTROL_MODE_AUTO);
                            req.set(CaptureRequest.CONTROL_AE_MODE, CaptureRequest.CONTROL_AE_MODE_ON);
                            req.set(CaptureRequest.CONTROL_AWB_MODE, CaptureRequest.CONTROL_AWB_MODE_AUTO);
                            session.setRepeatingRequest(req.build(), null, mCameraHandler);
                            mCallback.onPreviewConfigured(seq);
                        } catch (Throwable t) {
                            Log.w(FaceProtocol.TAG, "setRepeatingRequest failed (dual=" + useDual + ")", t);
                            if (useDual) configureSession(seq, previewSurface, false);
                            else mCallback.onCameraError(seq);
                        }
                    });
                }

                @Override
                public void onConfigureFailed(CameraCaptureSession session) {
                    mWorkerHandler.post(() -> {
                        if (seq != mActiveSeq) return;
                        if (useDual) configureSession(seq, previewSurface, false);
                        else mCallback.onCameraError(seq);
                    });
                }
            };
            mCameraDevice.createCaptureSession(new SessionConfiguration(
                    SessionConfiguration.SESSION_REGULAR, targets, mCameraHandler::post, callback));
        } catch (Throwable t) {
            if (useDual) configureSession(seq, previewSurface, false);
            else mCallback.onCameraError(seq);
        }
    }

    // Camera2 的 UV 平面可能交错也可能分离，末行不保证有填充字节。
    private void copyNv21(Image image, int w, int h) {
        Image.Plane[] planes = image.getPlanes();
        for (int i = 0; i < 3; i++) {
            Image.Plane plane = planes[i];
            ByteBuffer src = plane.getBuffer();
            int base = src.position();
            int step = plane.getPixelStride();
            int rows = i == 0 ? h : h / 2;
            for (int row = 0; row < rows; row++) {
                int start = base + row * plane.getRowStride();
                if (i == 0) {
                    src.position(start);
                    src.get(mNv21, row * w, w);
                } else {
                    int dst = w * h + row * w + (2 - i);
                    for (int x = 0; x < w / 2; x++)
                        mNv21[dst + 2 * x] = src.get(start + x * step);
                }
            }
        }
    }
}
