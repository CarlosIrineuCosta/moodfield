import react from '@vitejs/plugin-react';
import { defineConfig } from 'vite';

// The app embeds each file by name, so the output is flat and has no hashes.
export default defineConfig({
  base: './',
  plugins: [react()],
  build: {
    assetsDir: '',
    assetsInlineLimit: 0,
    modulePreload: false,
    rollupOptions: {
      output: {
        entryFileNames: 'app.js',
        chunkFileNames: '[name].js',
        assetFileNames: '[name][extname]',
      },
    },
  },
});
