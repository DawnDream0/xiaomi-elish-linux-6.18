package com.elish618.facesvc;

import android.os.Parcelable;
import android.util.Log;
import android.util.AtomicFile;
import android.system.Os;

import java.io.BufferedInputStream;
import java.io.BufferedOutputStream;
import java.io.DataInputStream;
import java.io.DataOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.lang.reflect.Constructor;
import java.security.SecureRandom;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/**
 * 人脸特征模板持久化存储与 android.hardware.face.Face Parcelable 构建器。
 */
final class FaceTemplateStore {
    static final int MAX_ENROLLED_FACES = 2;

    private static final String STORE_PATH = "/data/system/elish618_faces_v2.dat";
    private static final int STORE_MAGIC = 0x45364632; /* "E6F2" */

    static final class Template {
        int faceId;
        String name;
        long authenticatorId;
        float[] centroid;
        final List<float[]> exemplars = new ArrayList<>();
    }

    private final List<Template> mTemplates = new ArrayList<>();
    private final SecureRandom mRng = new SecureRandom();
    private Constructor<?> mFaceCtor;
    private int mBiometricChangeSeq = 1;

    FaceTemplateStore() {
        try {
            Class<?> faceCls = Class.forName("android.hardware.face.Face");
            mFaceCtor = faceCls.getConstructor(CharSequence.class, int.class, long.class);
        } catch (Throwable t) {
            Log.e(FaceProtocol.TAG, "Failed to resolve Face constructor", t);
        }
    }

    synchronized void loadFromDisk() {
        mTemplates.clear();
        File f = new File(STORE_PATH);
        if (!f.isFile()) return;
        try (DataInputStream in = new DataInputStream(new BufferedInputStream(new AtomicFile(f).openRead()))) {
            int magic = in.readInt();
            int dim = in.readInt();
            int count = in.readInt();
            if (magic != STORE_MAGIC || dim != FaceBiometricEngine.FEATURE_DIM || count < 0 || count > MAX_ENROLLED_FACES) {
                Log.w(FaceProtocol.TAG, "Ignoring incompatible face store");
                return;
            }
            for (int i = 0; i < count; i++) {
                Template t = new Template();
                t.faceId = in.readInt();
                t.name = in.readUTF();
                t.authenticatorId = in.readLong();
                t.centroid = new float[dim];
                for (int k = 0; k < dim; k++) {
                    t.centroid[k] = in.readFloat();
                }
                int exCount = in.readInt();
                if (exCount < 3 || exCount > 10) throw new java.io.IOException("Invalid face template");
                for (int e = 0; e < exCount; e++) {
                    float[] ex = new float[dim];
                    for (int k = 0; k < dim; k++) {
                        ex[k] = in.readFloat();
                    }
                    t.exemplars.add(ex);
                }
                mTemplates.add(t);
            }
            Log.i(FaceProtocol.TAG, "Loaded " + mTemplates.size() + " enrolled face template(s)");
        } catch (Throwable t) {
            Log.e(FaceProtocol.TAG, "Failed to load face templates", t);
            mTemplates.clear();
        }
    }

    synchronized int count() {
        return mTemplates.size();
    }

    synchronized long latestAuthenticatorId() {
        if (mTemplates.isEmpty()) return 0L;
        return mTemplates.get(mTemplates.size() - 1).authenticatorId;
    }

    long nextChallenge() {
        return mRng.nextLong();
    }

    synchronized int addEnrolledFace(List<float[]> samples) {
        int newId = 1;
        boolean used1 = false;
        for (Template t : mTemplates) {
            if (t.faceId == 1) used1 = true;
            if (t.faceId >= newId) newId = t.faceId + 1;
        }
        if (!used1) newId = 1;

        int dim = FaceBiometricEngine.FEATURE_DIM;
        float[] centroid = new float[dim];
        for (float[] s : samples) {
            for (int i = 0; i < dim; i++) {
                centroid[i] += s[i];
            }
        }
        float length = (float)Math.sqrt(FaceBiometricEngine.cosineSimilarity(centroid, centroid));
        for (int i = 0; i < dim; i++) centroid[i] /= length;

        Template tpl = new Template();
        tpl.faceId = newId;
        tpl.name = "人脸数据 " + newId;
        tpl.authenticatorId = mRng.nextLong();
        if (tpl.authenticatorId == 0L) tpl.authenticatorId = System.currentTimeMillis();
        tpl.centroid = centroid;
        for (float[] s : samples) {
            tpl.exemplars.add(Arrays.copyOf(s, s.length));
        }

        mTemplates.add(tpl);
        if (!saveToDiskLocked()) {
            mTemplates.remove(tpl);
            return 0;
        }
        syncSettingsLocked();
        return newId;
    }

    synchronized boolean remove(int faceId) {
        if (faceId == 0) {
            mTemplates.clear();
        } else {
            for (int i = mTemplates.size() - 1; i >= 0; i--) {
                if (mTemplates.get(i).faceId == faceId) {
                    mTemplates.remove(i);
                }
            }
        }
        if (!saveToDiskLocked()) {
            loadFromDisk();
            return false;
        }
        syncSettingsLocked();
        return true;
    }

    synchronized void rename(int faceId, String name) {
        if (name == null) return;
        for (Template t : mTemplates) {
            if (t.faceId == faceId) {
                t.name = name;
                saveToDiskLocked();
                break;
            }
        }
    }

    synchronized List<Parcelable> buildParcelableFaceList() {
        List<Parcelable> out = new ArrayList<>(mTemplates.size());
        for (Template t : mTemplates) {
            Parcelable p = createFaceParcelable(t.name, t.faceId);
            if (p != null) out.add(p);
        }
        return out;
    }

    synchronized Parcelable buildFaceParcelableForId(int faceId) {
        for (Template t : mTemplates) {
            if (t.faceId == faceId) {
                return createFaceParcelable(t.name, t.faceId);
            }
        }
        return null;
    }

    // 同时要求模板中心和至少两份姿态样本支持匹配，单个异常高分不能决定解锁。
    synchronized float matchBest(float[] descriptor, int[] outFaceId) {
        int bestId = 0;
        float bestScore = -1.0f;
        for (Template t : mTemplates) {
            float cSim = FaceBiometricEngine.cosineSimilarity(descriptor, t.centroid);
            float highest = -1f, second = -1f;
            for (float[] ex : t.exemplars) {
                float s = FaceBiometricEngine.cosineSimilarity(descriptor, ex);
                if (s > highest) {
                    second = highest;
                    highest = s;
                } else if (s > second) {
                    second = s;
                }
            }
            float score = Math.min(cSim, second);
            if (score > bestScore) {
                bestScore = score;
                bestId = t.faceId;
            }
        }
        outFaceId[0] = bestId;
        return bestScore;
    }

    synchronized boolean syncSettings() {
        return syncSettingsLocked();
    }

    private boolean syncSettingsLocked() {
        int count = mTemplates.size();
        boolean ok1 = FaceProtocol.putSecureIntUser0(FaceProtocol.SECURE_HAS_FEATURE, count);
        boolean ok2 = FaceProtocol.putSecureIntUser0(FaceProtocol.SECURE_VALID_FEATURE, count > 0 ? 1 : 0);
        mBiometricChangeSeq = (mBiometricChangeSeq == 1) ? 2 : 1;
        FaceProtocol.putSecureIntUser0(FaceProtocol.SECURE_BIOMETRIC_CHANGE, mBiometricChangeSeq);
        return ok1 && ok2;
    }

    private Parcelable createFaceParcelable(String name, int faceId) {
        if (mFaceCtor == null) return null;
        try {
            return (Parcelable) mFaceCtor.newInstance(name != null ? name : "", faceId, 0L);
        } catch (Throwable t) {
            Log.e(FaceProtocol.TAG, "createFaceParcelable failed", t);
            return null;
        }
    }

    private boolean saveToDiskLocked() {
        AtomicFile store = new AtomicFile(new File(STORE_PATH));
        FileOutputStream stream = null;
        try {
            stream = store.startWrite();
            Os.fchmod(stream.getFD(), 0600);
            DataOutputStream out = new DataOutputStream(new BufferedOutputStream(stream));
            int dim = FaceBiometricEngine.FEATURE_DIM;
            out.writeInt(STORE_MAGIC);
            out.writeInt(dim);
            out.writeInt(mTemplates.size());
            for (Template t : mTemplates) {
                out.writeInt(t.faceId);
                out.writeUTF(t.name != null ? t.name : "");
                out.writeLong(t.authenticatorId);
                for (int k = 0; k < dim; k++) out.writeFloat(t.centroid[k]);
                out.writeInt(t.exemplars.size());
                for (float[] ex : t.exemplars) {
                    for (int k = 0; k < dim; k++) out.writeFloat(ex[k]);
                }
            }
            out.flush();
            store.finishWrite(stream);
            return true;
        } catch (java.io.IOException | android.system.ErrnoException e) {
            store.failWrite(stream);
            Log.e(FaceProtocol.TAG, "Failed to save face templates", e);
            return false;
        }
    }
}
