#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/web.hpp>
#include <Geode/utils/async.hpp>
#include <Geode/utils/base64.hpp>
#include <Geode/utils/file.hpp>
#include <algorithm>
#include <cmath>
#include <unordered_set>

using namespace geode::prelude;

struct Estilo {
    ccColor3B fondo{20, 10, 45}, medio{60, 30, 110}, borde{0, 230, 255}, brillo{255, 60, 200};
    std::string patron = "ciudad";
    int densidad = 2;
    std::vector<matjson::Value> colores, formas; // solo al replicar una imagen
};

// Estilos sin internet, por palabras clave
static Estilo estiloLocal(std::string t) {
    t = utils::string::toLower(t);
    auto has = [&](char const* w) { return t.find(w) != std::string::npos; };
    Estilo e;
    if (has("fuego") || has("lava") || has("infierno"))
        e = {{35, 5, 0}, {110, 25, 0}, {255, 110, 0}, {255, 220, 60}, "montanas", 2};
    else if (has("hielo") || has("nieve") || has("cristal"))
        e = {{10, 30, 60}, {50, 110, 170}, {190, 240, 255}, {255, 255, 255}, "cristales", 2};
    else if (has("espacio") || has("galaxia") || has("noche"))
        e = {{3, 3, 18}, {30, 20, 70}, {150, 110, 255}, {255, 255, 220}, "estrellas", 3};
    else if (has("bosque") || has("naturaleza"))
        e = {{10, 35, 20}, {25, 80, 40}, {120, 230, 90}, {230, 255, 150}, "montanas", 2};
    else if (has("retro") || has("tron") || has("tecno"))
        e = {{10, 0, 20}, {70, 0, 100}, {0, 255, 200}, {255, 0, 160}, "rejilla", 2};
    return e;
}

static ccColor3B leerColor(matjson::Value const& v, ccColor3B def) {
    if (!v.isArray() || v.size() < 3) return def;
    auto c = [&](size_t i) {
        return static_cast<GLubyte>(std::clamp<int>(static_cast<int>(v[i].asInt().unwrapOr(0)), 0, 255));
    };
    return {c(0), c(1), c(2)};
}

static Estilo deJson(matjson::Value const& j) {
    Estilo e;
    e.fondo = leerColor(j["fondo"], e.fondo);
    e.medio = leerColor(j["medio"], e.medio);
    e.borde = leerColor(j["borde"], e.borde);
    e.brillo = leerColor(j["brillo"], e.brillo);
    e.patron = j["patron"].asString().unwrapOr("ciudad");
    e.densidad = std::clamp<int>(static_cast<int>(j["densidad"].asInt().unwrapOr(2)), 1, 3);
    if (j["colores"].isArray())
        for (size_t i = 0; i < std::min<size_t>(j["colores"].size(), 8); ++i) e.colores.push_back(j["colores"][i]);
    if (j["formas"].isArray())
        for (size_t i = 0; i < std::min<size_t>(j["formas"].size(), 200); ++i) e.formas.push_back(j["formas"][i]);
    return e;
}

static matjson::Value aJson(Estilo const& e) {
    auto rgb = [](ccColor3B c) {
        return matjson::Value(std::vector<matjson::Value>{int(c.r), int(c.g), int(c.b)});
    };
    return matjson::makeObject({
        {"fondo", rgb(e.fondo)}, {"medio", rgb(e.medio)}, {"borde", rgb(e.borde)},
        {"brillo", rgb(e.brillo)}, {"patron", e.patron}, {"densidad", e.densidad},
        {"colores", e.colores}, {"formas", e.formas}
    });
}

class $modify(DecoUI, EditorUI) {
    struct Fields {
        std::vector<Ref<GameObject>> creados;
        std::vector<std::pair<int, ccColor3B>> coloresAntes;
    };

    bool init(LevelEditorLayer* layer);
    void abrirDeco(CCObject*);

    void ponerColor(int canal, ccColor3B c, bool guardar) {
        auto action = m_editorLayer->m_effectManager->getColorAction(canal);
        if (!action) return;
        bool yaGuardado = std::any_of(m_fields->coloresAntes.begin(), m_fields->coloresAntes.end(),
            [canal](auto const& p) { return p.first == canal; });
        if (guardar && !yaGuardado) m_fields->coloresAntes.push_back({canal, action->m_fromColor});
        action->m_color = c;
        action->m_fromColor = c;
        action->m_toColor = c;
    }

    void borrarDeco() {
        std::unordered_set<GameObject*> mios;
        for (auto& o : m_fields->creados) mios.insert(o.data());
        // Solo se borra lo que todavia existe en el nivel
        std::vector<GameObject*> borrar;
        for (auto obj : CCArrayExt<GameObject*>(m_editorLayer->m_objects))
            if (mios.contains(obj)) borrar.push_back(obj);
        this->deselectAll();
        for (auto obj : borrar) m_editorLayer->removeObject(obj, true);
        m_fields->creados.clear();
        for (auto& [canal, color] : m_fields->coloresAntes) this->ponerColor(canal, color, false);
        m_fields->coloresAntes.clear();
        this->updateButtons();
    }

    int decorar(Estilo const& e) {
        // Zona: la seleccion, o todo el nivel
        std::vector<GameObject*> base;
        auto sel = this->getSelectedObjects();
        if (sel && sel->count() > 0)
            for (auto o : CCArrayExt<GameObject*>(sel)) base.push_back(o);
        else
            for (auto o : CCArrayExt<GameObject*>(m_editorLayer->m_objects)) base.push_back(o);

        float minX = 0.f, maxX = 900.f;
        if (!base.empty()) {
            minX = maxX = base.front()->getPositionX();
            for (auto o : base) {
                minX = std::min(minX, o->getPositionX());
                maxX = std::max(maxX, o->getPositionX());
            }
            maxX = std::max(maxX, minX + 600.f);
        }

        std::vector<std::pair<int, ccColor3B>> canales = {
            {900, e.medio}, {901, e.borde}, {902, e.brillo}, {1000, e.fondo}, {1001, e.medio}
        };
        for (size_t i = 0; i < e.colores.size(); ++i)
            canales.push_back({910 + static_cast<int>(i), leerColor(e.colores[i], e.borde)});
        for (auto& [canal, color] : canales) this->ponerColor(canal, color, true);

        int id = static_cast<int>(Mod::get()->getSettingValue<int64_t>("objeto"));
        std::string datos;
        int total = 0;
        auto add = [&](float x, float y, float sx, float sy, float rot, int canal, int zLayer) {
            if (total >= 6000) return;
            datos += fmt::format(
                "1,{},2,{:.1f},3,{:.1f},6,{:.0f},128,{:.3f},129,{:.3f},21,{},22,{},24,{},25,1,121,1;",
                id, x, y, rot, sx, sy, canal, canal, zLayer
            );
            ++total;
        };
        // Numero pseudoaleatorio estable entre 0 y 1
        auto azar = [](int i) {
            float v = std::sin(i * 12.9898f) * 43758.5453f;
            return v - std::floor(v);
        };

        float paso = 150.f / e.densidad;
        int n = std::min(static_cast<int>((maxX - minX) / paso) + 1, 1500);
        // Replica de imagen: se repite a lo largo de la zona
        if (!e.formas.empty() && !e.colores.empty()) {
            n = 0;
            int copias = std::min(static_cast<int>((maxX - minX) / 480.f) + 1, 40);
            for (int k = 0; k < copias; ++k)
                for (auto const& f : e.formas) {
                    if (!f.isArray() || f.size() < 6) continue;
                    auto v = [&f](size_t i) { return static_cast<float>(f[i].asDouble().unwrapOr(0)); };
                    float x = std::clamp(v(0), 0.f, 100.f), y = std::clamp(v(1), 0.f, 100.f);
                    float w = std::clamp(v(2), 1.f, 100.f), h = std::clamp(v(3), 1.f, 100.f);
                    int c = std::clamp(static_cast<int>(v(5)), 0, static_cast<int>(e.colores.size()) - 1);
                    add(minX + k * 480.f + x * 4.8f, 90 + y * 2.7f, w * 4.8f / 30.f, h * 2.7f / 30.f, v(4), 910 + c, -3);
                }
        }
        for (int i = 0; i < n; ++i) {
            float x = minX + i * paso, a = azar(i), b = azar(i + 5000);
            if (e.patron == "estrellas") {
                add(x, 150 + a * 240, .12f, .12f, 45, 902, -3);
                add(x + paso / 2, 150 + b * 240, .07f, .07f, 0, 901, -3);
            }
            else if (e.patron == "montanas") {
                float s = 2.f + a * 3.f;
                add(x, 90, s, s, 45, 900, -3);
                add(x, 90 + s * 20.f, .15f, .15f, 45, 902, -1);
            }
            else if (e.patron == "cristales") {
                float h = 1.5f + a * 3.f;
                add(x, 90 + h * 12.f, .5f, h, (b - .5f) * 40, 900, -3);
                add(x, 90 + h * 27.f, .25f, .25f, 45, 902, -1);
            }
            else if (e.patron == "rejilla") {
                add(x, 240, .06f, 10.f, 0, 900, -3);
                add(x, 150 + std::floor(a * 4) * 60, .3f, .3f, 45, 902, -1);
            }
            else { // ciudad
                float h = 2.f + a * 5.f, w = 1.f + b * 1.5f;
                add(x, 90 + h * 15.f, w, h, 0, 900, -3);
                add(x, 90 + h * 30.f, w, .1f, 0, 901, -1);
                add(x, 90 + h * 20.f, .2f, .2f, 0, 902, -1);
            }
        }

        // Bordes de neon alrededor de los bloques
        for (auto o : base) {
            auto r = o->getObjectRect();
            if (o->m_objectType != GameObjectType::Solid) continue;
            float w = r.size.width, h = r.size.height, cx = r.getMidX(), cy = r.getMidY();
            add(cx, r.getMaxY() - 1, w / 30.f, .07f, 0, 901, 5);
            add(cx, r.getMinY() + 1, w / 30.f, .07f, 0, 901, 5);
            add(r.getMinX() + 1, cy, .07f, h / 30.f, 0, 901, 5);
            add(r.getMaxX() - 1, cy, .07f, h / 30.f, 0, 901, 5);
        }

        this->deselectAll();
        auto nuevos = m_editorLayer->createObjectsFromString(datos, true, true);
        if (!nuevos) return 0;
        for (auto o : CCArrayExt<GameObject*>(nuevos)) m_fields->creados.push_back(o);
        this->updateButtons();
        return nuevos->count();
    }
};

class DecoPopup : public geode::Popup {
    DecoUI* m_ui = nullptr;
    TextInput* m_input = nullptr;
    CCLabelBMFont* m_estado = nullptr;
    async::TaskHolder<web::WebResponse> m_task;
    async::TaskHolder<file::PickResult> m_pick;
    Estilo m_ultimo;
    bool m_hayUltimo = false;
    int m_fav = 0;
    bool m_ocupado = false;

    bool init(DecoUI* ui) {
        if (!Popup::init(360.f, 280.f)) return false;
        m_ui = ui;
        this->setTitle("Deco IA");

        m_input = TextInput::create(280.f, "Ej: ciudad cyberpunk morada");
        m_input->setCommonFilter(CommonFilter::Any);
        m_input->setMaxCharCount(100);
        m_mainLayer->addChildAtPosition(m_input, Anchor::Center, {0, 80});

        m_estado = CCLabelBMFont::create("Selecciona bloques o decora todo", "bigFont.fnt");
        m_estado->setScale(.35f);
        m_mainLayer->addChildAtPosition(m_estado, Anchor::Center, {0, 50});

        auto boton = [this](char const* texto, float x, float y, auto fn) {
            auto item = CCMenuItemExt::createSpriteExtra(
                ButtonSprite::create(texto), [fn](auto) { fn(); });
            m_buttonMenu->addChildAtPosition(item, Anchor::Center, {x, y});
        };
        boton("Con IA", -105, 18, [this] { this->pedirIA(); });
        boton("Imagen", 0, 18, [this] { this->elegirImagen(); });
        boton("Sin net", 105, 18, [this] {
            if (!m_ocupado) this->aplicar(estiloLocal(m_input->getString()));
        });
        boton("<", -130, -30, [this] { this->moverFav(-1); });
        boton("Guardar fav", -45, -30, [this] { this->guardarFav(); });
        boton("Quitar", 60, -30, [this] { this->quitarFav(); });
        boton(">", 130, -30, [this] { this->moverFav(1); });
        boton("Usar fav", 0, -68, [this] { this->usarFav(); });
        boton("Tutorial", -75, -108, [] {
            FLAlertLayer::create("Como decorar",
                "1. Trabaja en una copia del nivel.\n"
                "2. Selecciona bloques, o nada para decorar todo.\n"
                "3. Escribe un estilo o elige una imagen.\n"
                "4. Si no te gusta, toca Borrar deco.\n"
                "5. Guarda tus estilos en favoritos.\n"
                "Consejo: usa 3 o 4 colores y no tapes los pinchos.",
                "OK")->show();
        });
        boton("Borrar deco", 70, -108, [this] {
            if (m_ocupado) return;
            m_ui->borrarDeco();
            m_estado->setString("Decoracion borrada");
        });
        return true;
    }

    using Lista = std::vector<matjson::Value>;
    static Lista favoritos() { return Mod::get()->getSavedValue<Lista>("favoritos", Lista{}); }

    void verFav(Lista const& l) {
        if (l.empty()) { m_estado->setString("No hay favoritos"); return; }
        auto nombre = l[m_fav]["nombre"].asString().unwrapOr("Sin nombre");
        m_estado->setString(fmt::format("Fav {}/{}: {}", m_fav + 1, l.size(), nombre).c_str());
    }
    void moverFav(int paso) {
        if (m_ocupado) return;
        auto l = favoritos();
        int t = static_cast<int>(l.size());
        if (t) m_fav = (m_fav + paso + t) % t;
        this->verFav(l);
    }
    void guardarFav() {
        if (m_ocupado) return;
        if (!m_hayUltimo) { m_estado->setString("Primero decora algo"); return; }
        auto l = favoritos();
        auto j = aJson(m_ultimo);
        auto nombre = std::string(m_input->getString());
        j["nombre"] = nombre.empty() ? std::string("Mi estilo") : nombre;
        l.push_back(j);
        m_fav = static_cast<int>(l.size()) - 1;
        Mod::get()->setSavedValue("favoritos", l);
        this->verFav(l);
    }
    void quitarFav() {
        if (m_ocupado) return;
        auto l = favoritos();
        if (m_fav < static_cast<int>(l.size())) l.erase(l.begin() + m_fav);
        m_fav = 0;
        Mod::get()->setSavedValue("favoritos", l);
        this->verFav(l);
    }
    void usarFav() {
        if (m_ocupado) return;
        auto l = favoritos();
        if (m_fav >= static_cast<int>(l.size())) return this->verFav(l);
        this->aplicar(deJson(l[m_fav]));
    }

    void elegirImagen() {
        if (m_ocupado) return;
        if (utils::string::trim(Mod::get()->getSettingValue<std::string>("api-key")).empty())
            return this->fallo("Pon tu API key en los ajustes");
        m_ocupado = true;
        m_estado->setString("Elige una imagen");
        m_pick.spawn(file::pick(file::PickMode::OpenFile, {}), [this](file::PickResult res) {
            m_ocupado = false;
            if (!res) return this->fallo("No se pudo abrir el archivo");
            auto ruta = res.unwrap();
            if (!ruta) return this->fallo("No elegiste imagen");
            auto data = file::readBinary(*ruta);
            if (!data) return this->fallo("No se pudo leer la imagen");
            auto bytes = data.unwrap();
            if (bytes.size() < 4 || bytes.size() > 4000000) return this->fallo("Usa una imagen de menos de 4 MB");
            std::string tipo;
            if (bytes[0] == 0x89 && bytes[1] == 'P') tipo = "image/png";
            else if (bytes[0] == 0xFF && bytes[1] == 0xD8) tipo = "image/jpeg";
            else return this->fallo("Solo PNG o JPG");
            this->enviar(
                "Replica la decoracion de esta imagen de Geometry Dash usando solo rectangulos. "
                "Responde SOLO un JSON con: fondo, medio, borde, brillo (arrays RGB), "
                "colores (maximo 8 arrays RGB) y formas (maximo 150 arrays "
                "[x,y,ancho,alto,rotacion,indiceColor]). x,y son el centro en una rejilla de 0 a 100, "
                "con y=0 abajo. Ignora el jugador y la interfaz.",
                utils::base64::encode(bytes, utils::base64::Base64Variant::Normal), tipo);
        });
    }

    void aplicar(Estilo const& e) {
        m_ultimo = e;
        m_hayUltimo = true;
        int n = m_ui->decorar(e);
        m_estado->setString(fmt::format("Listo: {} objetos", n).c_str());
    }

    void fallo(std::string const& msg) {
        m_ocupado = false;
        m_estado->setString(msg.c_str());
    }

    void pedirIA() {
        if (m_ocupado) return;
        auto key = utils::string::trim(Mod::get()->getSettingValue<std::string>("api-key"));
        auto texto = m_input->getString();
        if (key.empty()) return this->fallo("Pon tu API key en los ajustes");
        if (texto.empty()) return this->fallo("Escribe un estilo");

        std::string prompt =
            "Eres decorador de niveles de Geometry Dash. Responde SOLO un JSON con: "
            "fondo, medio, borde, brillo (arrays RGB), patron (ciudad, montanas, "
            "cristales, estrellas o rejilla) y densidad (1 a 3). Estilo pedido: " + texto;

        this->enviar(prompt);
    }

    void enviar(std::string const& prompt, std::string const& imagen = "", std::string const& tipo = "") {
        auto key = utils::string::trim(Mod::get()->getSettingValue<std::string>("api-key"));
        std::vector<matjson::Value> parts{matjson::makeObject({{"text", prompt}})};
        if (!imagen.empty())
            parts.push_back(matjson::makeObject({{"inlineData",
                matjson::makeObject({{"mimeType", tipo}, {"data", imagen}})}}));
        auto content = matjson::makeObject({{"parts", parts}});
        auto body = matjson::makeObject({
            {"contents", std::vector<matjson::Value>{content}},
            {"generationConfig", matjson::makeObject({{"responseMimeType", "application/json"}})}
        });

        web::WebRequest req;
        req.header("x-goog-api-key", key);
        req.bodyJSON(body);
        req.timeout(asp::Duration::fromSecs(90));

        m_ocupado = true;
        m_estado->setString("La IA esta pensando...");
        auto url = fmt::format(
            "https://generativelanguage.googleapis.com/v1beta/models/{}:generateContent",
            Mod::get()->getSettingValue<std::string>("modelo"));

        m_task.spawn(req.post(url), [this](web::WebResponse res) {
            if (!res.ok()) return this->fallo(fmt::format("Error de la IA: {}", res.code()));
            auto json = res.json();
            if (!json) return this->fallo("Respuesta no valida");
            auto root = json.unwrap();
            auto text = root["candidates"][0]["content"]["parts"][0]["text"].asString();
            if (!text) return this->fallo("La IA no respondio");
            auto parsed = matjson::parse(text.unwrap());
            if (!parsed) return this->fallo("La IA respondio mal, reintenta");
            auto j = parsed.unwrap();

            auto e = deJson(j);
            m_ocupado = false;
            this->aplicar(e);
        });
    }

public:
    static DecoPopup* create(DecoUI* ui) {
        auto ret = new DecoPopup();
        if (ret->init(ui)) {
            ret->autorelease();
            return ret;
        }
        delete ret;
        return nullptr;
    }
};

bool DecoUI::init(LevelEditorLayer* layer) {
    if (!EditorUI::init(layer)) return false;
    if (auto menu = this->getChildByID("undo-menu")) {
        auto spr = ButtonSprite::create("IA");
        spr->setScale(.6f);
        auto btn = CCMenuItemSpriteExtra::create(spr, this, menu_selector(DecoUI::abrirDeco));
        btn->setID("boton"_spr);
        menu->addChild(btn);
        menu->updateLayout();
    }
    return true;
}

void DecoUI::abrirDeco(CCObject*) {
    if (auto popup = DecoPopup::create(this)) popup->show();
}
