import React from "react";
import ReactDOM from "react-dom/client";
import App from "./App";
import { PhoneMirrorWindow } from "./components/PhoneMirrorWindow";
import "./index.css";

const isMirrorWindow =
  (window as unknown as { __SAMCAM_WINDOW__?: string }).__SAMCAM_WINDOW__ === "mirror" ||
  window.location.hash === "#mirror" ||
  new URLSearchParams(window.location.search).get("window") === "mirror";

ReactDOM.createRoot(document.getElementById("root") as HTMLElement).render(
  <React.StrictMode>
    {isMirrorWindow ? <PhoneMirrorWindow /> : <App />}
  </React.StrictMode>
);
