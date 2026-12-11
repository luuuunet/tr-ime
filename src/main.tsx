import { StrictMode } from 'react'
import { createRoot } from 'react-dom/client'
import './index.css'
import App from './App.tsx'
import FloatIME from './FloatIME.tsx'

const float = new URLSearchParams(location.search).get('mode') === 'float'

createRoot(document.getElementById('root')!).render(
  <StrictMode>
    {float ? <FloatIME /> : <App />}
  </StrictMode>,
)
