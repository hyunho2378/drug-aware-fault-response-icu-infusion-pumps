import { defineConfig } from 'vite';
import react from '@vitejs/plugin-react';

// The dashboard is served by inf-gateway on the QNX target. During development
// the same API is proxied from a running target (forwarded to localhost:8080).
export default defineConfig({
  plugins: [react()],
  server: { port: 5173, proxy: { '/api': process.env.LF_TARGET || 'http://127.0.0.1:8080' } },
  build: { outDir: 'dist', assetsInlineLimit: 0, chunkSizeWarningLimit: 800 },
});
