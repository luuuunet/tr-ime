import type { ServerResponse } from 'node:http'
import react from '@vitejs/plugin-react'
import { defineConfig, type Plugin } from 'vite'
import { loadHotwords } from './shared/hotwords.mjs'

async function sendHotwords(res: ServerResponse) {
  res.setHeader('Content-Type', 'application/json; charset=utf-8')
  const payload = await loadHotwords()
  res.end(JSON.stringify(payload))
}

function hotwordPlugin(): Plugin {
  return {
    name: 'tr-hotwords',
    configureServer(server) {
      server.middlewares.use('/api/hotwords', (req, res) => {
        void sendHotwords(res)
        void req
      })
    },
    configurePreviewServer(server) {
      server.middlewares.use('/api/hotwords', (req, res) => {
        void sendHotwords(res)
        void req
      })
    },
  }
}

export default defineConfig({
  base: './',
  plugins: [react(), hotwordPlugin()],
  server: { port: 5173, strictPort: true },
})
