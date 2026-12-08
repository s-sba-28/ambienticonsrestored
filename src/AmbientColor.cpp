#include "AmbientColor.hpp"

#include <algorithm>

static ColorWrapper interpolateColor(ColorWrapper const& from, ColorWrapper const& to, float progress) {
	auto interpolateChannel = [progress](GLubyte start, GLubyte end) {
		return static_cast<GLubyte>(static_cast<float>(start) + (static_cast<float>(end) - start) * progress + 0.5f);
	};

	return ColorWrapper(
		interpolateChannel(from.r, to.r),
		interpolateChannel(from.g, to.g),
		interpolateChannel(from.b, to.b)
	);
}

void AmbientColor::onChange(float dt) {
	auto layer = m_layer.lock();

	if (!layer) {
		// this means the user most likely exited the level
		return;
	}

	auto color = getScreenColor(layer);

	auto p1Color = color;
	auto p2Color = color;
	auto invertedColor = color.invert();

	if (Settings::invertColor == Settings::INVERT_BOTH) {
		p1Color = invertedColor;
		p2Color = invertedColor;
	} else if (Settings::invertColor == Settings::INVERT_P1) {
		p1Color = invertedColor;
	} else if (Settings::invertColor == Settings::INVERT_P2) {
		p2Color = invertedColor;
	}

	if (m_hasColor && p1Color == m_targetP1Color && p2Color == m_targetP2Color) {
		if (!m_isFading) {
			setIconColor(m_currentP1Color, layer->m_player1);
			setIconColor(m_currentP2Color, layer->m_player2, true);
		}
		return;
	}

	m_targetP1Color = p1Color;
	m_targetP2Color = p2Color;

	if (!m_hasColor || !Settings::fadeColorChange || Settings::updateTime < 1) {
		m_currentP1Color = p1Color;
		m_currentP2Color = p2Color;
		m_isFading = false;
		m_hasColor = true;
		setIconColor(m_currentP1Color, layer->m_player1);
		setIconColor(m_currentP2Color, layer->m_player2, true);
		return;
	}

	m_startP1Color = m_currentP1Color;
	m_startP2Color = m_currentP2Color;
	m_fadeElapsed = 0.f;
	m_fadeDuration = static_cast<float>(Settings::updateTime) / 1000.f;
	m_isFading = true;
}

void AmbientColor::onFade(float dt) {
	if (!m_isFading)
		return;

	auto layer = m_layer.lock();
	if (!layer) {
		m_isFading = false;
		return;
	}

	m_fadeElapsed = std::min(m_fadeElapsed + dt, m_fadeDuration);
	auto progress = m_fadeElapsed / m_fadeDuration;
	m_currentP1Color = interpolateColor(m_startP1Color, m_targetP1Color, progress);
	m_currentP2Color = interpolateColor(m_startP2Color, m_targetP2Color, progress);

	if (progress >= 1.f) {
		m_currentP1Color = m_targetP1Color;
		m_currentP2Color = m_targetP2Color;
		m_isFading = false;
	}

	setIconColor(m_currentP1Color, layer->m_player1);
	setIconColor(m_currentP2Color, layer->m_player2, true);
}

ColorWrapper AmbientColor::getRenderColor(GJBaseGameLayer* layer, CCSprite* bgSprite, Settings::ColorPicker picker) {
	if (!m_renderTexture) {
		m_renderTexture = CCRenderTexture::create(1, 1);
		if (!m_renderTexture)
			return ColorWrapper(0, 0, 0);
	}

	m_renderTexture->begin(); // Rendering block

	if (picker == Settings::PICKER_BG && bgSprite)
		bgSprite->visit();
	else
		layer->visit();

	m_renderTexture->end(); // Rendering block

	auto img = m_renderTexture->newCCImage();
	if (!img)
		return ColorWrapper(0, 0, 0);

	auto data = img->getData();
	if (!data) {
		delete img;
		return ColorWrapper(0, 0, 0);
	}

	ColorWrapper color = ColorWrapper(data[0], data[1], data[2]);

	delete img;

	return color;
}

CCSprite* AmbientColor::getPickSprite(GJBaseGameLayer* layer) {
	return layer->m_background;
}

ColorWrapper AmbientColor::getScreenColor(GJBaseGameLayer* layer) {
	m_pickPos = Settings::renderPosition;

	auto size = CCDirector::sharedDirector()->getWinSize();

	auto oldPos = layer->getPosition();

	// For getting the exact position on the screen, we will move the layer itself, because of the RenderTexture capabilities
	// For m_layer (which is the layer), we need negative numbers to move the layer off screen and get the exact position
	layer->setPositionX(-size.width * m_pickPos.x);
	layer->setPositionY(-size.height * m_pickPos.y);

	if (Settings::drawRenderPosition) {
		if (!m_renderPositionSprite) {
			m_renderPositionSprite = CCSprite::create("circle.png");
			if (m_renderPositionSprite)
				layer->addChild(m_renderPositionSprite);
		}
		if (m_renderPositionSprite) {
			m_renderPositionSprite->setPosition({static_cast<float>(size.width * m_pickPos.x), static_cast<float>(size.height * m_pickPos.y)});
		}
	} else if (m_renderPositionSprite) {
		m_renderPositionSprite->removeFromParentAndCleanup(true);
		m_renderPositionSprite = nullptr;
	}


	auto pickSprite = getPickSprite(layer);
	ColorWrapper color = getRenderColor(layer, pickSprite, Settings::colorPicker);

	if (Settings::debugColor) {
		ColorWrapper invertedColor = color.invert();
		log::info("Normal: ({} {} {}) | Inverted: ({} {} {})", color.r, color.g, color.b, invertedColor.r, invertedColor.g, invertedColor.b);
	}

	if (color == ColorWrapper(0, 0, 0) && Settings::changeMethodWhenBlack) {
		color = getRenderColor(layer, pickSprite, Settings::ColorPicker::PICKER_SCREEN);
	}

	layer->setPosition(oldPos);

	return color;
}



void AmbientColor::setIconColor(ColorWrapper color, PlayerObject* player, bool isP2) {
	// TODO: Fix bad colors after dashing without having both colors enabled
	if (!player)
		return;

	switch (isP2 ? Settings::p2Color : Settings::p1Color) {
		case Settings::COLOR_BOTH:
			player->setColor(color);
			player->setSecondColor(color);
			break;
		case Settings::COLOR_MAIN:
			player->setColor(color);
			break;
		case Settings::COLOR_SECONDARY:
			player->setSecondColor(color);
			break;
	}

	switch (isP2 ? Settings::p2Extra : Settings::p1Extra) {
		case Settings::EXTRA_GLOW:
			player->m_glowColor = color;
			player->updateGlowColor();
			break;
		case Settings::EXTRA_WAVE_TRAIL:
			if (player->m_isDart && player->m_waveTrail)
				player->m_waveTrail->setColor(color);
			break;
		case Settings::EXTRA_NONE:
			break;
	}
}