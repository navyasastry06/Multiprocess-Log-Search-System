import { defineConfig } from 'vite'
import react from '@vitejs/plugin-react'

const proxyTarget =
  process.env.VITE_E4_PROXY_TARGET ||
  process.env.VITE_E4_API_URL ||
  'http://127.0.0.1:18080'

// https://vitejs.dev/config/
export default defineConfig({
  plugins: [react()],
  base: './', // Relative paths so dist/index.html opens directly in any browser
  server: {
    port: 3000,
    open: false,
    proxy: {
      '/api': {
        target: proxyTarget,
        changeOrigin: false
      }
    }
  },
  preview: {
    port: 4173,
    proxy: {
      '/api': {
        target: proxyTarget,
        changeOrigin: false
      }
    }
  }
})
