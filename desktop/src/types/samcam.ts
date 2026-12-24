export type NavTab =
  | "dashboard"
  | "studio"
  | "profx"
  | "overlays"
  | "devices"
  | "effects"
  | "recording"
  | "virtualcam"
  | "settings";

export interface StreamOverlayConfig {
  showGrid: boolean;
  showVertical9x16: boolean;
  showCrosshair: boolean;
  showSafeGuides: boolean;
  showFaceBox: boolean;
  showCornerStatus: boolean;
  guideOpacity: number;
}

export interface FramingPreset {
  id: string;
  name: string;
  zoom: number;
  aeMode: "auto" | "manual";
  evIndex: number;
  iso: number;
  wbMode: string;
  wbKelvin: number;
  brightness: number;
  contrast: number;
  saturation: number;
  temperature: number;
}

export interface CameraCapability {
  id: string;
  label: string;
  lensType: string;
  facing: string;
  focalLengthMm: number;
  isLogicalMultiCam: boolean;
  physicalIds: string[];
  resolutions: string[];
  fpsOptions: number[];
  supportsHevc: boolean;
  minZoom: number;
  maxZoom: number;
  supportsExposureComp: boolean;
  evMin: number;
  evMax: number;
  evStep: number;
  supportsManualExposure: boolean;
  isoMin: number;
  isoMax: number;
  shutterMinNs: number;
  shutterMaxNs: number;
  supportsAeLock: boolean;
  supportsAutoFocus: boolean;
  supportsContinuousFocus: boolean;
  supportsManualFocus: boolean;
  minFocusDistance: number;
  wbModes: string[];
  supportsManualWb: boolean;
  supportsTorch: boolean;
  supportsHdr: boolean;
  supportsOis: boolean;
  supportsEis: boolean;
  supportsFaceDetection: boolean;
}

export interface DiscoveredDevice {
  id: string;
  name: string;
  manufacturer: string;
  model: string;
  androidVersion: string | null;
  sdkInt: number | null;
  usbSerial: string | null;
  usbStatus: string;
  transportKind: string;
  accessMode: string;
  compatibilityNote: string | null;
  wifiIp: string | null;
  wifiPort: number;
  wifiRssi: number | null;
  wifiSpeedMbps: number | null;
  wifiStandard: string | null;
  paired: boolean;
  adbWirelessReady: boolean;
  activeTransport: string | null;
  lastSeenMs: number;
}

export interface PairedDevice {
  deviceId: string;
  name: string;
  customAlias: string | null;
  lastIp: string;
  port: number;
  pairSecret: string;
  usbSerial: string | null;
  pairedAt: string;
}

export interface VideoEffectConfig {
  bgMode: "off" | "blur" | "image" | "video" | "solid" | "transparent" | "dim" | "greenscreen";
  segEngine: "auto" | "pc_quality" | "pc_fast" | "cpu";
  perfMode: "quality" | "balanced" | "performance";
  blurIntensity: number;
  dimAmount: number;
  edgeSoftness: number;
  solidColor: string;
  bgMediaPath: string;
  autoFrameEnabled: boolean;
  autoFrameHeadroom: number;
  autoFrameZoom: number;
  flipH: boolean;
  flipV: boolean;
  mirrorPreview: boolean;
  rotateDeg: number;
  brightness: number;
  contrast: number;
  saturation: number;
  gamma: number;
  sharpness: number;
  temperature: number;
  tint: number;
  virtualCamEnabled: boolean;
  previewQuality: "low" | "medium" | "high" | "native";
  micGain: number;
  micMuted: boolean;
  noiseSuppression: boolean;
  skinSmoothEnabled: boolean;
  skinSmoothIntensity: number;
  skinSmoothDetail: number;
  eyeContactEnabled: boolean;
  eyeContactStrength: number;
  autoLightEnabled: boolean;
  autoLightStrength: number;
  autoLightWarmth: number;
  autoFrameSmoothness: number;
  autoFrameDeadzone: number;
  lutPreset: "none" | "clean_studio" | "moody_film" | "cyberpunk_cool" | "warm_creator" | "monochrome";
  filmGrain: number;
  privacyMode: "off" | "freeze" | "brb";
  autoPauseAwaySec: number;
  perfOverlay: boolean;
}

export interface AppSettings {
  startWithWindows: boolean;
  minimizeToTray: boolean;
  theme: string;
  language: string;
  autoStartStream: boolean;
  smartConnect: boolean;
  preferUsb: boolean;
  autoReconnect: boolean;
  autoUpgradeToUsb: boolean;
  gpuMode: "auto" | "nvidia" | "d3d11" | "cpu";
  previewQuality: "low" | "medium" | "high" | "native";
  defaultResolution: string;
  defaultFps: number;
  defaultBitrateKbps: number;
  defaultCodec: "h264" | "hevc";
  qualityPreset: "low" | "balanced" | "high" | "ultra";
  recordingDir: string;
  screenshotDir: string;
  autoCleanupDays: number;
  audioEnabled: boolean;
  echoReduction: boolean;
  noiseSuppression: boolean;
}

export interface VirtualCamStatus {
  active: boolean;
  dshowRegistered: boolean;
  dshowScope: string;
  mfRegistered: boolean;
  mfActive: boolean;
  obsInstalled: boolean;
  obsPath: string;
  deviceName: string;
}

export interface TelemetrySnapshot {
  connected: boolean;
  streaming: boolean;
  connectionMode: string;
  activeDeviceId: string | null;
  activeDeviceName: string | null;
  manufacturer: string | null;
  androidVersion: string | null;
  accessMode: string;
  compatibilityNote: string | null;
  batteryPct: number | null;
  wifiRssi: number | null;
  wifiSpeedMbps: number | null;
  wifiStandard: string | null;
  cameras: CameraCapability[];
  activeCameraId: string;
  inWidth: number;
  inHeight: number;
  outWidth: number;
  outHeight: number;
  fps: number;
  bitrateKbps: number;
  throughputKbps: number;
  latencyMs: number;
  decodeMs: number;
  aiMs: number;
  encodeMs: number;
  droppedFrames: number;
  decoderName: string;
  aiProvider: string;
  recorderEncoder: string;
  gpuName: string;
  gpuUtilPct: number | null;
  gpuTempC: number | null;
  cpuUsagePct: number;
  memoryMb: number;
  recActive: boolean;
  recPaused: boolean;
  recSeconds: number;
  recBytes: number;
  audioLevelDb: number;
  faceDetected: boolean;
  faceBox: [number, number, number, number];
  previewWsPort: number;
  lastError: string | null;
  lastErrorHint: string | null;
  vcamStatus: VirtualCamStatus;
}

export interface DiagnosticsReport {
  adbFound: boolean;
  adbPath: string;
  adbVersion: string;
  adbDevicesRaw: string;
  engineLoaded: boolean;
  enginePath: string;
  modelsFound: string[];
  vcamDshowDll: string;
  vcamDshowRegistered: boolean;
  vcamMfDll: string;
  vcamMfRegistered: boolean;
  ffmpegFound: boolean;
  ffmpegPath: string;
  obsDetected: boolean;
  gpuInfo: string;
  serverJarFound: boolean;
  serverJarPath: string;
  localIps: string[];
}

export interface CameraUiControls {
  resolution: string;
  fps: number;
  bitrateKbps: number;
  useHevc: boolean;
  qualityPreset: "low" | "balanced" | "high" | "ultra";
  zoom: number;
  aeMode: "auto" | "manual";
  aeLock: boolean;
  evIndex: number;
  iso: number;
  shutterNs: number;
  afMode: "continuous" | "auto" | "manual";
  focusDistance: number;
  focusPeaking: boolean;
  wbMode: string;
  wbKelvin: number;
  wbTint: number;
  torch: boolean;
  hdr: boolean;
  stabilization: "off" | "ois" | "eis";
  faceDetect: boolean;
}
