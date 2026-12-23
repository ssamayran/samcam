package com.samcam.server;

import org.json.JSONArray;
import org.json.JSONObject;

import java.util.List;

public final class CameraCapability {
    public String id;
    public String label;
    public String lensType;
    public String facing;
    public float focalLengthMm;
    public boolean isLogicalMultiCam;
    public List<String> physicalIds;
    public List<String> resolutions;
    public List<Integer> fpsOptions;
    public boolean supportsHevc;
    public float minZoom;
    public float maxZoom;
    public boolean supportsExposureComp;
    public int evMin;
    public int evMax;
    public float evStep;
    public boolean supportsManualExposure;
    public int isoMin;
    public int isoMax;
    public long shutterMinNs;
    public long shutterMaxNs;
    public boolean supportsAeLock;
    public boolean supportsAutoFocus;
    public boolean supportsContinuousFocus;
    public boolean supportsManualFocus;
    public float minFocusDistance;
    public List<String> wbModes;
    public boolean supportsManualWb;
    public boolean supportsTorch;
    public boolean supportsHdr;
    public boolean supportsOis;
    public boolean supportsEis;
    public boolean supportsFaceDetection;

    public JSONObject toJson() {
        JSONObject obj = new JSONObject();
        try {
            obj.put("id", id);
            obj.put("label", label);
            obj.put("lensType", lensType);
            obj.put("facing", facing);
            obj.put("focalLengthMm", focalLengthMm);
            obj.put("isLogicalMultiCam", isLogicalMultiCam);
            obj.put("physicalIds", new JSONArray(physicalIds));
            obj.put("resolutions", new JSONArray(resolutions));
            obj.put("fpsOptions", new JSONArray(fpsOptions));
            obj.put("supportsHevc", supportsHevc);
            obj.put("minZoom", minZoom);
            obj.put("maxZoom", maxZoom);
            obj.put("supportsExposureComp", supportsExposureComp);
            obj.put("evMin", evMin);
            obj.put("evMax", evMax);
            obj.put("evStep", evStep);
            obj.put("supportsManualExposure", supportsManualExposure);
            obj.put("isoMin", isoMin);
            obj.put("isoMax", isoMax);
            obj.put("shutterMinNs", shutterMinNs);
            obj.put("shutterMaxNs", shutterMaxNs);
            obj.put("supportsAeLock", supportsAeLock);
            obj.put("supportsAutoFocus", supportsAutoFocus);
            obj.put("supportsContinuousFocus", supportsContinuousFocus);
            obj.put("supportsManualFocus", supportsManualFocus);
            obj.put("minFocusDistance", minFocusDistance);
            obj.put("wbModes", new JSONArray(wbModes));
            obj.put("supportsManualWb", supportsManualWb);
            obj.put("supportsTorch", supportsTorch);
            obj.put("supportsHdr", supportsHdr);
            obj.put("supportsOis", supportsOis);
            obj.put("supportsEis", supportsEis);
            obj.put("supportsFaceDetection", supportsFaceDetection);
        } catch (Throwable ignored) {}
        return obj;
    }
}
