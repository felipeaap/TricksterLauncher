#include "Language.h"

#include <filesystem>
#include <fstream>
#include <mutex>
#include <shared_mutex>
#include <algorithm>
#include <unordered_set>

#include "Config.h"
#include "json.hpp"

namespace lang
{
namespace
{
    std::shared_mutex s_langMutex;
    std::string s_currentLanguage = "en-us";

    std::string NormalizeCode(const std::string& code) noexcept
    {
        std::string lower;
        lower.reserve(code.size());
        for (char c : code)
            lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));

        if (lower.rfind("pt", 0) == 0)
            return "pt-br";
        if (lower.rfind("th", 0) == 0)
            return "th-th";
        if (lower.rfind("en", 0) == 0)
            return "en-us";

        return lower;
    }

    const Dictionary kEnglishLanguages = 
    {
        {"splash_check",                 "Verifying file: "},
        {"launcher_waiting_server",      "Waiting for server response..."},
        {"launcher_checking",            "Connecting to server..."},
        {"launcher_worker_complete",     "Update complete!"},
        {"launcher_worker_maintenance",  "In Maintenance!"},
        {"launcher_worker_downloading",  "Downloading"},
        {"launcher_game_start",          "GAME START"},
        {"launcher_options",             "OPTION"},
        {"launcher_exit",                "EXIT"},
        {"launcher_verify",              "CHECK FILES"},
        {"launcher_check",               "CHECK FILES"},
        {"launcher_site_desc",           "You can visit our website by"},
        {"launcher_site_click",          "CLICKING HERE"},
        {"launcher_update_launch_fail",  "Failed to launch the updated launcher."},
        {"launcher_update_download_fail","Failed to download the updated launcher."},
        {"launcher_update_check_fail",   "Failed to check for launcher updates."},
        {"launcher_filelist_building",   "Creating update list..."},
        {"launcher_setup_fail",          "Failed to open trickster settings!"},
        {"launcher_copy_fail",           "Failed to open the launcher!"},
        {"launcher_login_account",       "Account ID"},
        {"launcher_login_password",      "Password"},
        {"launcher_login_connect",       "CONNECT"},
        {"launcher_login_back",          "BACK"},
        {"launcher_login_remember",      "Remember ID"},
        {"launcher_multi_client",        "Multi-Client"},
        {"launcher_saved_accounts",      "Saved Accounts"},
        {"launcher_new_account",         "+ New Account"},
        {"launcher_no_saved_accounts",   "No saved accounts"},
        {"launcher_game_launched_multi", "Game started! Ready for another account."},
        {"launcher_game_running",        "Trickster is running. Please close the game to update."},
        {"launcher_play",              "Play"},
        {"launcher_connect_short",     "Log in"},
        {"launcher_verify_short",      "Verify"},
        {"launcher_options_short",     "Options"},
        {"launcher_accounts_title",    "Accounts"},
        {"launcher_add_account",       "Add account"},
        {"launcher_login_title",       "Log in to an account"},
        {"launcher_banner_tag",        "NEWS"},
        {"launcher_files_progress",    "File {done} of {total}"},
        {"launcher_account_playing",   "Playing now"},
        {"launcher_account_saved_password", "Password saved · 1 click"},
        {"launcher_account_needs_password", "Asks for password"},
        {"launcher_account_menu_hint", "Account options"},
        {"launcher_account_type_password", "Log in typing the password"},
        {"launcher_remove_account",    "Remove account"},
        {"launcher_no_accounts_hint",  "No saved accounts yet. Add one to log in with a single click next time."},
        {"launcher_clients_open_badge", "{n} open"},
        {"launcher_authenticating",    "Authenticating account..."},
        {"launcher_account_will_ask_password", "Your password will be asked before playing"},
        {"launcher_play_locked_hint",  "Wait for the update to finish to play"},
        {"launcher_preflight_checking", "Confirming the latest version..."},
        {"launcher_preflight_update", "A new update was published. Updating before you play..."},
        {"launcher_preflight_repair", "Some game files are missing or were changed. Repairing before you play..."},
        {"launcher_preflight_offline", "Couldn't confirm the latest version. Check your connection and try again."},
        {"launcher_verified_badge", "Client verified · v{version} · {files} files"},
        {"launcher_save_password",     "Save password"},
        {"launcher_save_password_hint", "Encrypted with your Windows account (DPAPI). Only you, on this PC, can use it."},
        {"launcher_quick_login_tag",   "1-click"},
        {"launcher_quick_login_hint",  "Log in right away with the saved password"},
        {"launcher_forget_password",   "Forget saved password"},
        {"launcher_clients_running",   "{n} game client(s) open - pick another account"},
        {"launcher_saved_password_invalid", "Saved password could not be read. Please type it again."},
        {"launcher_folder_not_writable", "The game folder is read-only, so updates cannot be installed.\nMove the game to a folder you own (for example C:\\Games\\Trickster) instead of Program Files."},
        {"launcher_download_paused",   "Download paused"},
        {"launcher_download_cancelled", "Download cancelled. Click CHECK FILES to resume."},
        {"launcher_retry_in",          "Connection lost - retrying in {s}s..."},
        {"launcher_pause",             "PAUSE"},
        {"launcher_resume",            "RESUME"},
        {"launcher_cancel",            "CANCEL"},
        {"settings_title",               "Game settings"},
        {"settings_tab_video",           "Video & display"},
        {"settings_tab_audio",           "Audio"},
        {"settings_tab_graphics",        "Graphics & capture"},
        {"settings_tab_language",        "Language"},
        {"settings_resolution",          "Screen resolution"},
        {"settings_fullscreen",          "Full screen"},
        {"settings_sound_enable",        "Enable sound"},
        {"settings_sound_stereo",        "Stereo audio (2 channels)"},
        {"settings_sound_freq",          "Frequency"},
        {"settings_sound_bit",           "Bit depth"},
        {"settings_sound_channels",      "Max audio channels"},
        {"settings_3d_effect",           "3D effects"},
        {"settings_map_effect",          "Map effects"},
        {"settings_capture_format",      "Screenshot format"},
        {"settings_capture_quality",     "JPEG quality"},
        {"settings_save",                "Save"},
        {"settings_cancel",              "Cancel"},
        {"settings_defaults",            "Restore defaults"},
        {"settings_saved_success",       "Settings saved to registry!"},
        {"settings_suggested_btn",       "Auto-detect"},
        {"settings_lang_label",          "Launcher language"},
        {"settings_subtitle",            "Saved for the game and used the next time it starts."},
        {"settings_resolution_tip",      "Use 1024 x 768 for the classic 4:3 look, or a 16:9 size for widescreen monitors."},
        {"settings_fullscreen_hint",     "Uses the whole monitor instead of a window."},
        {"settings_sound_hint",          "Music and sound effects in game."},
        {"settings_3d_hint",             "Turn off on older computers for more FPS."},
        {"settings_map_hint",            "Weather and ambient effects on maps."},
        {"settings_quality_hint",        "Only used when the format is JPG."},
        {"settings_custom_res",          "Custom"},
        {"settings_freq_high",           "44,100 Hz (high)"},
        {"settings_freq_low",            "22,050 Hz (low)"},
        {"settings_bit_high",            "16-bit (high quality)"},
        {"settings_bit_low",             "8-bit (standard)"},
        {"settings_quality_low",         "Low"},
        {"settings_quality_middle",      "Medium"},
        {"settings_quality_high",        "High"},
        {"settings_quality_very_high",   "Very high"},
        {"settings_lang_hint",           "Changes the launcher text right away."},
        {"status_online",                "Server Online"},
        {"status_maintenance",           "Maintenance"},
        {"status_unknown",               "Unknown"},
        {"status_offline",               "No connection"},
    };

    const Dictionary kPortugueseLanguages =
    {
        {"splash_check",                 "Verificando arquivo: "},
        {"launcher_waiting_server",      "Aguardando resposta do servidor..."},
        {"launcher_checking",            "Conectando ao servidor..."},
        {"launcher_worker_complete",     "Atualização concluída!"},
        {"launcher_worker_maintenance",  "Em Manutenção!"},
        {"launcher_worker_downloading",  "Baixando"},
        {"launcher_game_start",          "INICIAR JOGO"},
        {"launcher_options",             "OPÇÕES"},
        {"launcher_exit",                "SAIR"},
        {"launcher_verify",              "VERIFICAR ARQUIVOS"},
        {"launcher_check",               "VERIFICAR ARQUIVOS"},
        {"launcher_site_desc",           "Você pode visitar nosso site"},
        {"launcher_site_click",          "CLICANDO AQUI"},
        {"launcher_update_launch_fail",  "Falha ao iniciar o launcher atualizado."},
        {"launcher_update_download_fail","Falha ao baixar o launcher atualizado."},
        {"launcher_update_check_fail",   "Falha ao verificar atualizações do servidor."},
        {"launcher_filelist_building",   "Criando lista de arquivos..."},
        {"launcher_setup_fail",          "Falha ao abrir as configurações do Trickster!"},
        {"launcher_copy_fail",           "Falha ao abrir o launcher!"},
        {"launcher_login_account",       "Usuário / ID"},
        {"launcher_login_password",      "Senha"},
        {"launcher_login_connect",       "CONECTAR"},
        {"launcher_login_back",          "VOLTAR"},
        {"launcher_login_remember",      "Lembrar ID"},
        {"launcher_multi_client",        "Multi-Client"},
        {"launcher_saved_accounts",      "Contas Salvas"},
        {"launcher_new_account",         "+ Nova Conta"},
        {"launcher_no_saved_accounts",   "Nenhuma conta salva"},
        {"launcher_game_launched_multi", "Jogo iniciado! Pronto para conectar outra conta."},
        {"launcher_game_running",        "O Trickster já está em execução. Feche o jogo para atualizar."},
        {"launcher_play",              "Jogar"},
        {"launcher_connect_short",     "Entrar"},
        {"launcher_verify_short",      "Verificar"},
        {"launcher_options_short",     "Opções"},
        {"launcher_accounts_title",    "Contas"},
        {"launcher_add_account",       "Adicionar conta"},
        {"launcher_login_title",       "Entrar em uma conta"},
        {"launcher_banner_tag",        "NOVIDADES"},
        {"launcher_files_progress",    "Arquivo {done} de {total}"},
        {"launcher_account_playing",   "Jogando agora"},
        {"launcher_account_saved_password", "Senha salva · 1 clique"},
        {"launcher_account_needs_password", "Pede senha"},
        {"launcher_account_menu_hint", "Opções da conta"},
        {"launcher_account_type_password", "Entrar digitando a senha"},
        {"launcher_remove_account",    "Remover conta"},
        {"launcher_no_accounts_hint",  "Nenhuma conta salva ainda. Adicione uma para entrar com um clique da próxima vez."},
        {"launcher_clients_open_badge", "{n} aberto(s)"},
        {"launcher_authenticating",    "Autenticando conta..."},
        {"launcher_account_will_ask_password", "A senha será pedida antes de jogar"},
        {"launcher_play_locked_hint",  "Aguarde a atualização terminar para jogar"},
        {"launcher_preflight_checking", "Confirmando a versão mais recente..."},
        {"launcher_preflight_update", "Saiu uma atualização nova. Atualizando antes de jogar..."},
        {"launcher_preflight_repair", "Há arquivos do jogo faltando ou alterados. Reparando antes de jogar..."},
        {"launcher_preflight_offline", "Não foi possível confirmar a versão mais recente. Verifique sua conexão e tente de novo."},
        {"launcher_verified_badge", "Cliente verificado · v{version} · {files} arquivos"},
        {"launcher_save_password",     "Salvar senha"},
        {"launcher_save_password_hint", "Criptografada com sua conta do Windows (DPAPI). Só você, neste PC, consegue usá-la."},
        {"launcher_quick_login_tag",   "1 clique"},
        {"launcher_quick_login_hint",  "Entrar direto com a senha salva"},
        {"launcher_forget_password",   "Esquecer senha salva"},
        {"launcher_clients_running",   "{n} cliente(s) aberto(s) - escolha outra conta"},
        {"launcher_saved_password_invalid", "Não foi possível ler a senha salva. Digite-a novamente."},
        {"launcher_folder_not_writable", "A pasta do jogo é somente leitura, então as atualizações não podem ser instaladas.\nMova o jogo para uma pasta sua (por exemplo C:\\Jogos\\Trickster) em vez de Arquivos de Programas."},
        {"launcher_download_paused",   "Download pausado"},
        {"launcher_download_cancelled", "Download cancelado. Clique em VERIFICAR ARQUIVOS para retomar."},
        {"launcher_retry_in",          "Conexão perdida - tentando novamente em {s}s..."},
        {"launcher_pause",             "PAUSAR"},
        {"launcher_resume",            "RETOMAR"},
        {"launcher_cancel",            "CANCELAR"},
        {"settings_title",               "Configurações do jogo"},
        {"settings_tab_video",           "Vídeo e tela"},
        {"settings_tab_audio",           "Áudio"},
        {"settings_tab_graphics",        "Gráficos e captura"},
        {"settings_tab_language",        "Idioma"},
        {"settings_resolution",          "Resolução de tela"},
        {"settings_fullscreen",          "Tela cheia"},
        {"settings_sound_enable",        "Ativar som"},
        {"settings_sound_stereo",        "Áudio estéreo (2 canais)"},
        {"settings_sound_freq",          "Frequência"},
        {"settings_sound_bit",           "Qualidade de bits"},
        {"settings_sound_channels",      "Canais Máximos de Áudio"},
        {"settings_3d_effect",           "Efeitos 3D"},
        {"settings_map_effect",          "Efeitos do mapa"},
        {"settings_capture_format",      "Formato da captura de tela"},
        {"settings_capture_quality",     "Qualidade JPEG"},
        {"settings_save",                "Salvar"},
        {"settings_cancel",              "Cancelar"},
        {"settings_defaults",            "Restaurar padrões"},
        {"settings_saved_success",       "Configurações salvas no registro com sucesso!"},
        {"settings_suggested_btn",       "Detectar"},
        {"settings_lang_label",          "Idioma do launcher"},
        {"settings_subtitle",            "Salvas para o jogo e usadas na próxima vez que ele abrir."},
        {"settings_resolution_tip",      "Use 1024 x 768 para o visual clássico 4:3, ou um tamanho 16:9 para monitores widescreen."},
        {"settings_fullscreen_hint",     "Usa o monitor inteiro em vez de uma janela."},
        {"settings_sound_hint",          "Músicas e efeitos sonoros no jogo."},
        {"settings_3d_hint",             "Desative em computadores mais antigos para ganhar FPS."},
        {"settings_map_hint",            "Clima e efeitos de ambiente nos mapas."},
        {"settings_quality_hint",        "Só é usada quando o formato é JPG."},
        {"settings_custom_res",          "Personalizada"},
        {"settings_freq_high",           "44.100 Hz (alta)"},
        {"settings_freq_low",            "22.050 Hz (baixa)"},
        {"settings_bit_high",            "16 bits (alta qualidade)"},
        {"settings_bit_low",             "8 bits (padrão)"},
        {"settings_quality_low",         "Baixa"},
        {"settings_quality_middle",      "Média"},
        {"settings_quality_high",        "Alta"},
        {"settings_quality_very_high",   "Muito alta"},
        {"settings_lang_hint",           "Muda os textos do launcher na hora."},
        {"status_online",                "Servidor Online"},
        {"status_maintenance",           "Manutenção"},
        {"status_unknown",               "Verificando..."},
        {"status_offline",               "Sem conexão"},
    };

    const Dictionary kThaiLanguages =
    {
        {"splash_check",                 "กำลังตรวจสอบไฟล์: "},
        {"launcher_waiting_server",      "กำลังรอการตอบกลับจากเซิร์ฟเวอร์..."},
        {"launcher_checking",            "กำลังเชื่อมต่อเซิร์ฟเวอร์..."},
        {"launcher_worker_complete",     "อัปเดตเสร็จสมบูรณ์!"},
        {"launcher_worker_maintenance",  "เซิร์ฟเวอร์ปิดปรับปรุง!"},
        {"launcher_worker_downloading",  "กำลังดาวน์โหลด"},
        {"launcher_game_start",          "เริ่มเกม"},
        {"launcher_options",             "ตั้งค่า"},
        {"launcher_exit",                "ออก"},
        {"launcher_verify",              "ตรวจไฟล์"},
        {"launcher_check",               "ตรวจไฟล์"},
        {"launcher_site_desc",           "คุณสามารถเข้าชมเว็บไซต์ของเราโดย"},
        {"launcher_site_click",          "คลิกที่นี่"},
        {"launcher_update_launch_fail",  "ไม่สามารถเปิดตัวเปิดเกมที่อัปเดตได้"},
        {"launcher_update_download_fail","ไม่สามารถดาวน์โหลดการอัปเดตได้"},
        {"launcher_update_check_fail",   "ไม่สามารถตรวจสอบการอัปเดตได้"},
        {"launcher_filelist_building",   "กำลังสร้างรายการอัปเดต..."},
        {"launcher_setup_fail",          "ไม่สามารถเปิดการตั้งค่า Trickster ได้!"},
        {"launcher_copy_fail",           "ไม่สามารถเปิดตัวเปิดเกมได้!"},
        {"launcher_login_account",       "ไอดีผู้เล่น"},
        {"launcher_login_password",      "รหัสผ่าน"},
        {"launcher_login_connect",       "เข้าสู่ระบบ"},
        {"launcher_login_back",          "ย้อนกลับ"},
        {"launcher_login_remember",      "จำไอดี"},
        {"launcher_multi_client",        "เปิดหลายจอ"},
        {"launcher_saved_accounts",      "บัญชีที่บันทึกไว้"},
        {"launcher_new_account",         "+ บัญชีใหม่"},
        {"launcher_no_saved_accounts",   "ไม่มีบัญชีที่บันทึกไว้"},
        {"launcher_game_launched_multi", "เริ่มเกมแล้ว! พร้อมสำหรับเปิดอีกบัญชี"},
        {"launcher_game_running",        "เกม Trickster กำลังทำงานอยู่ กรุณาปิดเกมก่อนอัปเดต"},
        {"launcher_play",              "เล่นเกม"},
        {"launcher_connect_short",     "เข้าสู่ระบบ"},
        {"launcher_verify_short",      "ตรวจสอบ"},
        {"launcher_options_short",     "ตั้งค่า"},
        {"launcher_accounts_title",    "บัญชี"},
        {"launcher_add_account",       "เพิ่มบัญชี"},
        {"launcher_login_title",       "เข้าสู่ระบบบัญชี"},
        {"launcher_banner_tag",        "ข่าวสาร"},
        {"launcher_files_progress",    "ไฟล์ {done} จาก {total}"},
        {"launcher_account_playing",   "กำลังเล่นอยู่"},
        {"launcher_account_saved_password", "บันทึกรหัสผ่านแล้ว · 1 คลิก"},
        {"launcher_account_needs_password", "ต้องใส่รหัสผ่าน"},
        {"launcher_account_menu_hint", "ตัวเลือกบัญชี"},
        {"launcher_account_type_password", "เข้าสู่ระบบโดยพิมพ์รหัสผ่าน"},
        {"launcher_remove_account",    "ลบบัญชี"},
        {"launcher_no_accounts_hint",  "ยังไม่มีบัญชีที่บันทึกไว้ เพิ่มบัญชีเพื่อเข้าเล่นได้ในคลิกเดียวครั้งหน้า"},
        {"launcher_clients_open_badge", "เปิดอยู่ {n}"},
        {"launcher_authenticating",    "กำลังตรวจสอบบัญชี..."},
        {"launcher_account_will_ask_password", "จะถามรหัสผ่านก่อนเข้าเล่น"},
        {"launcher_play_locked_hint",  "รอให้อัปเดตเสร็จก่อนจึงจะเล่นได้"},
        {"launcher_preflight_checking", "กำลังยืนยันเวอร์ชันล่าสุด..."},
        {"launcher_preflight_update", "มีอัปเดตใหม่ กำลังอัปเดตก่อนเข้าเล่น..."},
        {"launcher_preflight_repair", "ไฟล์เกมบางไฟล์หายไปหรือถูกแก้ไข กำลังซ่อมแซมก่อนเข้าเล่น..."},
        {"launcher_preflight_offline", "ไม่สามารถยืนยันเวอร์ชันล่าสุดได้ โปรดตรวจสอบการเชื่อมต่อแล้วลองอีกครั้ง"},
        {"launcher_verified_badge", "ตรวจสอบไคลเอนต์แล้ว · v{version} · {files} ไฟล์"},
        {"launcher_save_password",     "บันทึกรหัสผ่าน"},
        {"launcher_save_password_hint", "เข้ารหัสด้วยบัญชี Windows ของคุณ (DPAPI) ใช้ได้เฉพาะคุณบนเครื่องนี้เท่านั้น"},
        {"launcher_quick_login_tag",   "1 คลิก"},
        {"launcher_quick_login_hint",  "เข้าสู่ระบบทันทีด้วยรหัสผ่านที่บันทึกไว้"},
        {"launcher_forget_password",   "ลบรหัสผ่านที่บันทึกไว้"},
        {"launcher_clients_running",   "เปิดเกมอยู่ {n} จอ - เลือกบัญชีอื่นได้เลย"},
        {"launcher_saved_password_invalid", "อ่านรหัสผ่านที่บันทึกไว้ไม่ได้ กรุณาพิมพ์ใหม่"},
        {"launcher_folder_not_writable", "โฟลเดอร์เกมเป็นแบบอ่านอย่างเดียว จึงไม่สามารถติดตั้งอัปเดตได้\nกรุณาย้ายเกมไปยังโฟลเดอร์ของคุณ (เช่น C:\\Games\\Trickster) แทน Program Files"},
        {"launcher_download_paused",   "หยุดดาวน์โหลดชั่วคราว"},
        {"launcher_download_cancelled", "ยกเลิกการดาวน์โหลดแล้ว กด ตรวจสอบไฟล์ เพื่อดาวน์โหลดต่อ"},
        {"launcher_retry_in",          "การเชื่อมต่อขาดหาย - กำลังลองใหม่ใน {s} วินาที..."},
        {"launcher_pause",             "หยุดชั่วคราว"},
        {"launcher_resume",            "ดาวน์โหลดต่อ"},
        {"launcher_cancel",            "ยกเลิก"},
        {"settings_title",               "ตั้งค่าเกม"},
        {"settings_tab_video",           "การแสดงผล"},
        {"settings_tab_audio",           "เสียง"},
        {"settings_tab_graphics",        "กราฟิกและภาพ"},
        {"settings_tab_language",        "ภาษา"},
        {"settings_resolution",          "ความละเอียดหน้าจอ"},
        {"settings_fullscreen",          "เต็มจอ"},
        {"settings_sound_enable",        "เปิดเสียง"},
        {"settings_sound_stereo",        "ระบบเสียงสเตอริโอ (2 ช่อง)"},
        {"settings_sound_freq",          "ความถี่"},
        {"settings_sound_bit",           "บิตเรต"},
        {"settings_sound_channels",      "ช่องสัญญาณเสียงสูงสุด"},
        {"settings_3d_effect",           "เอฟเฟกต์ 3D"},
        {"settings_map_effect",          "เอฟเฟกต์แผนที่"},
        {"settings_capture_format",      "รูปแบบภาพหน้าจอ"},
        {"settings_capture_quality",     "คุณภาพ JPEG"},
        {"settings_save",                "บันทึก"},
        {"settings_cancel",              "ยกเลิก"},
        {"settings_defaults",            "ค่าเริ่มต้น"},
        {"settings_saved_success",       "บันทึกการตั้งค่าลงในรีจิสทรีสำเร็จ!"},
        {"settings_suggested_btn",       "ตรวจจับอัตโนมัติ"},
        {"settings_lang_label",          "ภาษาของตัวเปิดเกม"},
        {"settings_subtitle",            "บันทึกไว้สำหรับเกม และใช้ในครั้งถัดไปที่เปิดเกม"},
        {"settings_resolution_tip",      "ใช้ 1024 x 768 สำหรับภาพแบบคลาสสิก 4:3 หรือขนาด 16:9 สำหรับจอไวด์สกรีน"},
        {"settings_fullscreen_hint",     "ใช้ทั้งหน้าจอแทนการเปิดเป็นหน้าต่าง"},
        {"settings_sound_hint",          "เพลงและเสียงเอฟเฟกต์ในเกม"},
        {"settings_3d_hint",             "ปิดในคอมพิวเตอร์รุ่นเก่าเพื่อเพิ่ม FPS"},
        {"settings_map_hint",            "สภาพอากาศและเอฟเฟกต์บรรยากาศในแผนที่"},
        {"settings_quality_hint",        "ใช้เฉพาะเมื่อรูปแบบเป็น JPG"},
        {"settings_custom_res",          "กำหนดเอง"},
        {"settings_freq_high",           "44,100 Hz (สูง)"},
        {"settings_freq_low",            "22,050 Hz (ต่ำ)"},
        {"settings_bit_high",            "16 บิต (คุณภาพสูง)"},
        {"settings_bit_low",             "8 บิต (มาตรฐาน)"},
        {"settings_quality_low",         "ต่ำ"},
        {"settings_quality_middle",      "ปานกลาง"},
        {"settings_quality_high",        "สูง"},
        {"settings_quality_very_high",   "สูงมาก"},
        {"settings_lang_hint",           "เปลี่ยนข้อความของตัวเปิดเกมทันที"},
        {"status_online",                "เซิร์ฟเวอร์เปิด"},
        {"status_maintenance",           "ปิดปรับปรุง"},
        {"status_unknown",               "กำลังตรวจสอบ"},
        {"status_offline",               "ไม่มีการเชื่อมต่อ"},
    };

    std::vector<std::filesystem::path> GetCandidateDirectories(const std::wstring& exeDir)
    {
        std::vector<std::filesystem::path> dirs;
        if (!exeDir.empty())
        {
            dirs.push_back(std::filesystem::path(exeDir) / L"LauncherData" / L"lang");
            dirs.push_back(std::filesystem::path(exeDir) / L"lang");
        }
        dirs.push_back(std::filesystem::path(L"LauncherData/lang"));
        dirs.push_back(std::filesystem::path(L"lang"));
        return dirs;
    }

    bool InternalLoad(const std::wstring& exeDir, const std::string& languageCode) noexcept
    {
        const std::string norm = NormalizeCode(languageCode);

        // 1. Initialize with English as universal base fallback
        Languages = kEnglishLanguages;

        // 2. Overlay built-in dictionary if matching known standard
        if (norm == "pt-br")
        {
            for (const auto& [k, v] : kPortugueseLanguages)
                Languages[k] = v;
        }
        else if (norm == "th-th")
        {
            for (const auto& [k, v] : kThaiLanguages)
                Languages[k] = v;
        }

        s_currentLanguage = norm;

        // 3. Look for external JSON translation file in candidate directories
        const std::vector<std::string> fileNames = {
            norm + ".json",
            languageCode + ".json",
            (norm.size() >= 2 ? norm.substr(0, 2) + ".json" : "")
        };

        const auto candidateDirs = GetCandidateDirectories(exeDir);
        bool loadedFromFile = false;

        for (const auto& dir : candidateDirs)
        {
            std::error_code ec;
            if (!std::filesystem::exists(dir, ec))
                continue;

            for (const auto& fname : fileNames)
            {
                if (fname.empty()) continue;
                const auto filePath = dir / fname;
                if (!std::filesystem::exists(filePath, ec))
                    continue;

                std::ifstream file(filePath);
                if (!file.is_open())
                    continue;

                const auto j = nlohmann::json::parse(file, nullptr, /*allow_exceptions=*/false);
                if (j.is_discarded() || !j.is_object())
                    continue;

                for (auto it = j.begin(); it != j.end(); ++it)
                {
                    if (it.value().is_string())
                    {
                        Languages[it.key()] = it.value().get<std::string>();
                    }
                }

                if (j.contains("region_flag") && j["region_flag"].is_string())
                {
                    config::Region = j["region_flag"].get<std::string>();
                }
                else if (norm == "th-th")
                {
                    config::Region = "thailand";
                }
                else
                {
                    config::Region = "english";
                }

                loadedFromFile = true;
                break;
            }

            if (loadedFromFile)
                break;
        }

        if (!loadedFromFile)
        {
            if (norm == "th-th")
                config::Region = "thailand";
            else
                config::Region = "english";
        }

        config::Language = norm;
        return loadedFromFile;
    }
} // namespace

Dictionary Languages = kEnglishLanguages;

bool Load(const std::wstring& exeDir, const std::string& languageCode) noexcept
{
    try
    {
        std::unique_lock<std::shared_mutex> lock(s_langMutex);

        std::string targetCode = languageCode;
        if (targetCode.empty())
        {
            if (!config::Language.empty())
                targetCode = config::Language;
            else if (config::Region == "thailand")
                targetCode = "th-th";
            else
                targetCode = "en-us";
        }

        const bool loaded = InternalLoad(exeDir, targetCode);
        return loaded || (targetCode == "en" || targetCode == "en-us" ||
                          targetCode == "pt" || targetCode == "pt-br" ||
                          targetCode == "th" || targetCode == "th-th");
    }
    catch (...) {}

    return false;
}

void SetLanguage(const std::string& languageCode, const std::wstring& exeDir) noexcept
{
    try
    {
        std::unique_lock<std::shared_mutex> lock(s_langMutex);
        InternalLoad(exeDir, languageCode);
        config::Save(exeDir);
    }
    catch (...) {}
}

std::string GetCurrentLanguage() noexcept
{
    std::shared_lock<std::shared_mutex> lock(s_langMutex);
    return s_currentLanguage;
}

std::vector<LanguageInfo> GetAvailableLanguages(const std::wstring& exeDir) noexcept
{
    std::shared_lock<std::shared_mutex> lock(s_langMutex);
    std::vector<LanguageInfo> result;
    std::unordered_set<std::string> seenCodes;

    auto addLanguage = [&](const std::string& code, const std::string& displayName, const std::string& region)
    {
        const std::string norm = NormalizeCode(code);
        if (seenCodes.find(norm) == seenCodes.end())
        {
            seenCodes.insert(norm);
            result.push_back({ norm, displayName, region });
        }
    };

    // Scan external JSON files in candidate folders
    const auto candidateDirs = GetCandidateDirectories(exeDir);
    for (const auto& dir : candidateDirs)
    {
        std::error_code ec;
        if (!std::filesystem::exists(dir, ec))
            continue;

        for (const auto& entry : std::filesystem::directory_iterator(dir, ec))
        {
            if (entry.is_regular_file() && entry.path().extension() == ".json")
            {
                std::ifstream f(entry.path());
                if (!f.is_open()) continue;

                const auto j = nlohmann::json::parse(f, nullptr, false);
                if (j.is_discarded() || !j.is_object()) continue;

                const std::string fileStem = entry.path().stem().string();
                const std::string norm = NormalizeCode(fileStem);

                std::string defaultName = norm;
                if (norm == "en-us") defaultName = "English (US)";
                else if (norm == "pt-br") defaultName = "Português (Brasil)";
                else if (norm == "th-th") defaultName = "ภาษาไทย (Thai)";

                const std::string dispName = j.value("language_name", defaultName);
                const std::string region = j.value("region_flag", (norm == "th-th") ? "thailand" : "english");

                addLanguage(norm, dispName, region);
            }
        }
    }

    // Ensure our standard supported languages are always present even if external files are missing
    addLanguage("en-us", "English (US)", "english");
    addLanguage("pt-br", "Português (Brasil)", "english");
    addLanguage("th-th", "ภาษาไทย (Thai)", "thailand");

    return result;
}

bool IsThai() noexcept
{
    std::shared_lock<std::shared_mutex> lock(s_langMutex);
    return s_currentLanguage == "th" || s_currentLanguage == "th-th";
}

std::string GetString(const std::string& key) noexcept 
{
    try
    {
        std::shared_lock<std::shared_mutex> lock(s_langMutex);
        auto it = Languages.find(key);
        if (it != Languages.end())
            return it->second;

        // Fallback to English dictionary if missing in current language
        auto fallbackIt = kEnglishLanguages.find(key);
        if (fallbackIt != kEnglishLanguages.end())
            return fallbackIt->second;
    }
    catch (...) {}

    return key;
}

} // namespace lang