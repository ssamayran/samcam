import React from "react";
import ReactDOM from "react-dom/client";
import App from "./App";
import { PhoneMirrorWindow } from "./components/PhoneMirrorWindow";
import "./index.css";

const isMirrorWindow = new URLSearchParams(window.location.search).get("window") === "mirror";

ReactDOM.createRoot(document.getElementById("root") as HTMLElement).render(
  <React.StrictMode>
    {isMirrorWindow ? <PhoneMirrorWindow /> : <App />}
  </React.StrictMode>
);
