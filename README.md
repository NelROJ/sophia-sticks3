# Sophia StickS3

Assistente pessoal por voz e texto rodando no **M5Stack StickS3 (ESP32-S3)**, integrada à API do **Google Gemini** (chat + síntese de voz nativa), previsão do tempo em tempo real via **Open-Meteo**, gerenciamento inteligente de Wi-Fi com suporte opcional ao teclado **Unit CardKB v1.1** e ferramentas embarcadas de diagnóstico de rede, Bluetooth LE e infravermelho.

---

## Recursos

- **Interação por voz em português (pt-BR):** captura de áudio via microfone interno, reamostragem para 8 kHz na PSRAM (menor latência) e retentativa automática em picos temporários (HTTP 503/429).
- **Retorno falado nativo (Gemini TTS):** sintetiza as respostas usando `gemini-3.8-flash-lite-tts` com a mesma chave de API do Gemini, amplificação digital de PCM com limitador suave e suporte opcional à Google Cloud Text-to-Speech API.
- **Previsão do tempo em tempo real:** consulta gratuita via **Open-Meteo** (temperatura, sensação térmica, umidade, vento, mín/máx e chance de chuva) por cidade informada na voz ou localização aproximada por IP.
- **Wi-Fi inteligente por prioridade:**
  1. Rede principal (casa).
  2. Rede móvel/roteador do celular (fallback automático).
  3. Última rede externa conectada.
  4. **Seletor híbrido:** escaneia redes 2.4 GHz e permite digitar a senha simultaneamente pelo **Unit CardKB v1.1** ou pelo navegador do celular (`Sophia-StickS3-Setup`).
- **Rotação automática da tela:** ajusta automaticamente entre os dois lados horizontais (`rotation = 1` e `3`) e modo retrato (`0`) via IMU, mantendo a orientação congelada quando o aparelho está apoiado sobre a mesa.
- **Ferramentas acionadas por voz:** status do aparelho (bateria, sinal Wi-Fi, IP, canal e PSRAM), auditoria de canais Wi-Fi 2.4 GHz, teste de portas TCP comuns, monitoramento passivo de canal Wi-Fi (*deauth*), varredura BLE, beacon BLE temporário de teste e clonagem/disparo de controle infravermelho (IR).

---

## Hardware compatível

- **Obrigatório:** M5Stack StickS3 (ESP32-S3, 8 MB Flash, 8 MB PSRAM, codec ES8311 + amplificador AW8737, IMU, IR).
- **Opcional:** M5Stack Unit CardKB v1.1 (teclado QWERTY I2C no endereço `0x5F` a 100 kHz, conectado à porta Grove HY2.0-4P / Port.A).

---

## Controles e atalhos

| Controle | Ação | Função |
| :--- | :--- | :--- |
| **Botão 1** (frontal azul / `KEY1`) | Segurar | Gravar comando de voz para a Sophia |
| **Botão 1** (`KEY1`) | 1 clique (no menu Wi-Fi) | Selecionar a rede destacada |
| **Botão 2** (lateral cinza central / `KEY2`) | 1 clique | Rolar texto longo ou interromper a fala |
| **Botão 2** (`KEY2`) | Clique duplo | Alternar entre modo **VOZ** (`[VOZ]`) e silencioso (`[TXT]`) |
| **Botão 2** (`KEY2`) | Segurar (~1,5 s) | Clonar controle remoto IR no perfil `tv` |
| **Botão 2** (`KEY2`) | Segurar ao ligar | Abrir Portal Web completo de configuração (`SETUP`) |
| **Botão 3** (lateral recuado junto ao LED verde) | 1 clique / 2 cliques / Segurar | Ligar ou reiniciar / Desligar / Modo Download USB |
| **Unit CardKB v1.1** (opcional) | `Esc` | Abrir o seletor híbrido de Wi-Fi a qualquer momento |
| **Unit CardKB v1.1** (opcional) | `Up` / `Down` | Navegar na lista de redes ou rolar respostas na tela |
| **Unit CardKB v1.1** (opcional) | `Tab` / `Enter` / `Back` | Re-escanear redes / Confirmar / Apagar caractere |

> No **Unit CardKB v1.1**, um clique em `Shift` (LED vermelho) ativa maiúscula única e clique duplo trava; o mesmo vale para `Sym` (LED verde) para símbolos.

---

## Instalação e configuração

### Pré-requisitos

1. [Visual Studio Code](https://code.visualstudio.com/) com a extensão **PlatformIO IDE**.
2. Uma chave gratuita da Gemini API gerada no [Google AI Studio](https://aistudio.google.com/apikey).

### Passo a passo

1. Clone este repositório e abra a pasta no VS Code:
   ```bash
   git clone [https://github.com/NelROJ/sophia-sticks3.git](https://github.com/NelROJ/sophia-sticks3.git)
   ```
2. **Opcional (configuração antes de compilar):** copie `include/secrets.example.h` para `include/secrets.h` e preencha seu Wi-Fi e sua `DEFAULT_GEMINI_KEY`. O arquivo `include/secrets.h` já está listado no `.gitignore` para não ser enviado ao Git.
3. Conecte o M5Stack StickS3 via cabo USB-C e clique em **Upload (`→`)** no PlatformIO.
4. **Configuração pelo celular (sem criar `secrets.h`):**
   - No primeiro boot sem credenciais (ou ligando segurando `KEY2`), o aparelho cria a rede Wi-Fi **`Sophia-StickS3-Setup`** (senha: `sophia1234`).
   - Conecte seu celular nessa rede, abra `http://192.168.4.1`, informe seu Wi-Fi 2.4 GHz, a cidade padrão para o clima e sua **Gemini API Key**, e clique em **Salvar e Reiniciar**.

---

## Privacidade e uso responsável

- Cada usuário utiliza sua própria chave de API do Google Gemini; o firmware não envia dados para servidores intermediários de terceiros além das APIs configuradas (Google Gemini, Open-Meteo e `ip-api.com` para localização aproximada por IP quando nenhuma cidade é informada).
- As ferramentas embarcadas de auditoria Wi-Fi, teste de portas TCP, monitoramento passivo de canal, BLE e infravermelho destinam-se **exclusivamente** a aprendizado, diagnóstico e testes em redes e equipamentos próprios ou expressamente autorizados.

---

## Licença

Distribuído sob a licença **MIT**. Consulte o arquivo [`LICENSE`](LICENSE) para mais detalhes.