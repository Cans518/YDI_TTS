import { defineConfig } from 'vite'
import vue from '@vitejs/plugin-vue'
import tailwindcss from '@tailwindcss/vite'
import { readFileSync } from 'node:fs'

export default defineConfig({
  base: './',
  publicDir: '../assets',
  plugins: [
    vue(),
    tailwindcss(),
    {
      name: 'tailwind-license',
      generateBundle() {
        this.emitFile({
          type: 'asset',
          fileName: 'licenses/tailwindcss.txt',
          source: readFileSync(new URL('./node_modules/tailwindcss/LICENSE', import.meta.url)),
        })
      },
    },
  ],
  build: {
    outDir: 'dist',
    emptyOutDir: true,
    assetsInlineLimit: 0,
    target: 'es2022',
    minify: 'terser',
    terserOptions: { compress: { passes: 2 } },
    rollupOptions: { output: { inlineDynamicImports: true } },
    license: { fileName: 'licenses/frontend.txt' },
  },
})
