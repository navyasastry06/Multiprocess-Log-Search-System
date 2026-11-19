import { defineConfig } from 'vite'
import react from '@vitejs/plugin-react'

// https://vitejs.dev/config/
export default defineConfig({
  plugins: [react()],
  base: './', // Relative paths so dist/index.html opens directly in any browser
  server: {
    port: 3000,
    open: true
  }
})
