// SPDX-FileCopyrightText: Copyright 2026 Vibeden contributors
// SPDX-License-Identifier: GPL-3.0-or-later

#pragma once

#include <string>

#include <QImage>
#include <QPixmap>

#include "yuzu/theme/leaves.h"
#include "yuzu/theme/manifest.h"
#include "yuzu/theme/panel_state.h"

class QBoxLayout;
class QLabel;
class QToolButton;

namespace DesktopTheme {

// One `panel` node (8.4 item 2): an optional title bar (title, "_" and "x") over a column of the
// node's children, inside the node's nine-slice frame. It does not decide its state: the buttons
// ask (CollapseClicked, CloseClicked) and ThemeHost answers with SetState, so the command, the
// buttons and the menu go through one place that also saves it.
class PanelWidget : public SizedWidget {
    Q_OBJECT

public:
    // `frame` is the decoded frame image (null: no frame).
    PanelWidget(const Node& node, QImage frame, QWidget* parent = nullptr);

    [[nodiscard]] const std::string& Id() const {
        return id;
    }
    [[nodiscard]] QString Title() const;
    [[nodiscard]] QBoxLayout* BodyLayout() const {
        return body_layout;
    }
    [[nodiscard]] QWidget* Body() const {
        return body;
    }
    // Null when the node declares no title, no title bar style and no button.
    [[nodiscard]] QWidget* TitleBar() const {
        return title_bar;
    }
    [[nodiscard]] QToolButton* CollapseButton() const {
        return collapse_button;
    }
    [[nodiscard]] QToolButton* CloseButton() const {
        return close_button;
    }

    void SetState(PanelState state);
    [[nodiscard]] PanelState State() const {
        return state;
    }

    // The layout's own show and hide (visible, visibleWhen) are kept apart from Closed: the panel
    // shows only when the layout wants it and the player did not close it.
    void setVisible(bool visible) override;

signals:
    void CollapseClicked();
    void CloseClicked();

protected:
    void paintEvent(QPaintEvent* event) override;
    void changeEvent(QEvent* event) override;

private:
    void ApplyState();
    void Retranslate();

    std::string id;
    QPixmap frame; // converted once; painted at every paint
    std::array<int, 4> slice{};
    QSize declared_max;
    QWidget* title_bar = nullptr;
    QLabel* title_label = nullptr;
    QToolButton* collapse_button = nullptr;
    QToolButton* close_button = nullptr;
    QWidget* body = nullptr;
    QBoxLayout* body_layout = nullptr;
    PanelState state = PanelState::Open;
    bool wanted = true;
};

} // namespace DesktopTheme
