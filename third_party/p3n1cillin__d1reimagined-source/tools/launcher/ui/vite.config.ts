// SPDX-FileCopyrightText: Copyright 2026 Project Tiger contributors
// SPDX-License-Identifier: GPL-2.0-or-later
import { defineConfig } from "vitest/config";
import react from "@vitejs/plugin-react";
import { readFileSync } from "node:fs";
import { fileURLToPath, URL } from "node:url";

export default defineConfig({
  plugins: [
    react(),
    {
      // Destiny.exe serves /assets/mark.png from its own resources; the Linux and macOS launchers serve this folder.
      name: "emblem",
      generateBundle() {
        this.emitFile({ type: "asset", fileName: "assets/mark.png", source: readFileSync(new URL("../../../branding/mark-512.png", import.meta.url)) });
      },
    },
  ],
  base: "/",
  resolve: { alias: { "@": fileURLToPath(new URL("./src", import.meta.url)) } },
  build: {
    target: "es2022",
    sourcemap: false,
    rollupOptions: {
      output: {
        entryFileNames: "assets/app.js",
        chunkFileNames: "assets/[name].js",
        assetFileNames: "assets/app.[ext]",
      },
    },
  },
  test: { environment: "node" },
});
