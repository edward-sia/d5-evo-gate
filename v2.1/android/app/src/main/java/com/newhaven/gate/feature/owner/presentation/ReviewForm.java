package com.newhaven.gate.feature.owner.presentation;

import static com.newhaven.gate.R.color.*;

import android.text.Editable;
import android.text.InputType;
import android.text.TextWatcher;
import android.widget.*;
import com.google.android.material.button.MaterialButton;
import com.newhaven.gate.core.presentation.AccessPresentation;
import com.newhaven.gate.core.presentation.GateSession;
import com.newhaven.gate.core.presentation.NewhavenViews;

public final class ReviewForm {
    private final GateSession session;
    private EditText label, unit;

    public ReviewForm(GateSession session) { this.session = session; }

    private EditText field(NewhavenViews ui, String hint, String initial) {
        EditText input = new EditText(ui.getContext());
        input.setHint(hint);
        input.setContentDescription(hint);
        input.setText(initial);
        input.setSingleLine(true);
        input.setInputType(InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_FLAG_CAP_SENTENCES);
        input.setTextColor(ui.color(nh_ink));
        input.setHintTextColor(ui.color(nh_sub));
        ui.add(input, 12);
        return input;
    }

    public void saveFields() {
        if (label != null && unit != null) session.editDraft(label.getText().toString(), unit.getText().toString());
    }

    public void render(NewhavenViews ui, Runnable submit, Runnable cancel) {
        ui.title("Review request");
        ui.requestId(session.draft().id());
        label = field(ui, "Device name", session.draftLabel());
        unit = field(ui, "Unit (optional)", session.draftUnit());
        CheckBox confirmed = ui.add(new CheckBox(ui.getContext()), 12);
        confirmed.setText("I confirmed the sender");
        confirmed.setTextColor(ui.color(nh_ink));
        confirmed.setMinHeight(ui.dp(48));
        confirmed.setChecked(session.senderConfirmed());
        MaterialButton grant = ui.primary("Grant access", 0, submit);
        Runnable validate = () -> {
            boolean enabled = AccessPresentation.canGrant(label.getText().toString(), session.senderConfirmed());
            grant.setEnabled(enabled);
            grant.setAlpha(enabled ? 1 : .55f);
        };
        confirmed.setOnCheckedChangeListener((v, checked) -> {
            session.confirmSender(checked);
            validate.run();
        });
        label.addTextChangedListener(new TextWatcher() {
            public void beforeTextChanged(CharSequence s, int start, int count, int after) {}
            public void onTextChanged(CharSequence s, int start, int before, int count) {}
            public void afterTextChanged(Editable text) { validate.run(); }
        });
        validate.run();
        ui.link("Cancel", 0, cancel);
    }
}
