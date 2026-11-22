import React from "react";
import ReactDOM from "react-dom/client";
import { BrowserRouter } from "react-router-dom";
import { I18n } from "./i18n";
import { App } from "./App";
import "./style.css";
ReactDOM.createRoot(document.getElementById("root")!).render(
  <React.StrictMode>
    <BrowserRouter>
      <I18n>
        <App />
      </I18n>
    </BrowserRouter>
  </React.StrictMode>,
);
