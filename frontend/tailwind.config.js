/** @type {import('tailwindcss').Config} */
export default {
  darkMode: 'class',
  content: [
    "./index.html",
    "./src/**/*.{js,ts,jsx,tsx}",
  ],
  theme: {
    extend: {
      colors: {
        warmBg: '#FAF9F6',
        warmCream: '#F2EFE7',
        warmTaupe: '#887B70',
        warmCharcoal: '#262624',
        warmMuted: '#706D67',
        warmBorder: '#E5E0D8',
      },
      fontFamily: {
        sans: ['Inter', 'Manrope', 'system-ui', '-apple-system', 'sans-serif'],
        mono: ['"Fira Code"', 'monospace']
      }
    },
  },
  plugins: [],
}
