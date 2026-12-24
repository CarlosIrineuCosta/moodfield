import react from '@vitejs/plugin-react';
import { defineConfig } from 'vite';

// The app embeds each file by name, so the output is flat and has no hashes.
export default defineConfig({
  base: './',
  plugins: [react(), {
    // The app opens the page as a local file. There a browser refuses modules and the crossorigin attribute.
    name: 'local-file',
    transformIndexHtml: { order: 'post', handler: (html) => html.replace('type="module" crossorigin', 'defer').replaceAll(' crossorigin', '') },
  }],
  build: {
    assetsDir: '',
    assetsInlineLimit: 0,
    modulePreload: false,
    rollupOptions: {
      output: {
        format: 'iife',
        entryFileNames: 'app.js',
        chunkFileNames: '[name].js',
        assetFileNames: '[name][extname]',
      },
    },
  },
});
