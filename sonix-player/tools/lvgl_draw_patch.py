"""Sonix: the work LVGL 9.6.0 does more than once, done once.

Idempotent; all or nothing, and it refuses a tree it does not know rather than
patching part of it (tools/lvgl_evdev_frames.py is the same idea).

  lv_label   Every label that changes waits for the end of the next layout. It
             used to wait as an event callback of its own on the display, so
             with a few thousand labels made at start-up every display event
             walked a list a few thousand long: half of the start-up. They wait
             in a list of their own now, behind one callback.
             And a label keeps the number its text has in the language file
             (lang.c), so that a change of language need not guess from the word
             what was meant by it: one word of German stands for three of Russian.
             The words in an empty text field (lv_textarea) are noted the same way.
  lv_refr    The page on the top layer (the player, a sheet at full height) was
             drawn over whatever lies under it, which had just been drawn in
             full for nobody. What covers the area is looked for on the top
             layer first, the way LVGL does it for screens. And while one screen
             slides in over another neither of them covers the area, so the whole
             of it was painted white first; the two together do cover it.
  lv_obj_pos What changed on an object is handed to the player before it is noted for
             repainting (lv_obj_repaint_cb, src/gui/shell/sx_frame.c): what of it lies
             behind the status bar and the mini player nobody sees, and the two of
             them were painted again with every step of whatever moved there.
  lv_image   A picture without holes was asked whether it covers an area, and
             the answer was always no: the object's own check had said so first,
             for want of a background. A cover that fills its place had the
             plate, the panel and the page behind it painted under it every time.
  lv_draw_sw_img
             An A8 image took `recolor` whatever `recolor_opa` said, so one
             nobody tints came out black. It is a white picture now, tinted as
             a white ARGB8888 one is; that is what lets the icons be kept as
             A8, at a quarter of their size.
  lv_bidi    Every line of text was taken apart into runs of one direction each
             time it was drawn, in a language that has one. A line without a
             letter written from the right is copied as it is.
  lv_text_ap Every text given to a label went through the joining of Arabic
             letters: into an array of codes, through another, and back into the
             bytes it had been. One without an Arabic letter is copied as it is.
"""
from pathlib import Path
import argparse

LABEL_H = 'src/widgets/label/lv_label_private.h'
LABEL_C = 'src/widgets/label/lv_label.c'
TEXTAREA_H = 'src/widgets/textarea/lv_textarea_private.h'
TEXTAREA_C = 'src/widgets/textarea/lv_textarea.c'
REFR_C = 'src/core/lv_refr.c'
OBJ_H = 'src/core/lv_obj_private.h'
POS_C = 'src/core/lv_obj_pos.c'
IMG_C = 'src/draw/sw/lv_draw_sw_img.c'
IMAGE_C = 'src/widgets/image/lv_image.c'
BIDI_C = 'src/misc/lv_bidi.c'
AP_C = 'src/misc/lv_text_ap.c'

EDITS = [
    # ---- labels waiting for the layout
    (LABEL_H, 1, '''    lv_point_t text_size;
};
''', '''    lv_point_t text_size;

    /* Sonix: the labels waiting for the end of the next layout (need_refr_text) */
    struct _lv_label_t * pending_prev;
    struct _lv_label_t * pending_next;
};
'''),
    (LABEL_C, 1, '''static void lv_label_mark_need_refr_text(lv_obj_t * obj);
#if LV_USE_OBSERVER
''', '''static void lv_label_mark_need_refr_text(lv_obj_t * obj);
static void pending_add(lv_label_t * label);
static void pending_remove(lv_label_t * label);
#if LV_USE_OBSERVER
'''),
    (LABEL_C, 1, '''/**********************
 *  STATIC VARIABLES
 **********************/
#if LV_USE_OBJ_PROPERTY
static const lv_property_ops_t lv_label_properties[] = {
''', '''/**********************
 *  STATIC VARIABLES
 **********************/
/* Sonix: labels whose text is laid out again once the next layout is done,
 * oldest first. One display, as everywhere in this player. */
static lv_label_t * pending_head;
static lv_label_t * pending_tail;
static uint32_t pending_count;
static lv_display_t * pending_disp;

#if LV_USE_OBJ_PROPERTY
static const lv_property_ops_t lv_label_properties[] = {
'''),
    (LABEL_C, 1, '''#endif /*LV_USE_TRANSLATION*/

    lv_display_t * disp = lv_obj_get_display(obj);
    lv_display_remove_event_cb_with_user_data(disp, update_layout_completed_cb, obj);
}
''', '''#endif /*LV_USE_TRANSLATION*/

    pending_remove(label);
}
'''),
    (LABEL_C, 1, '''    if(!label->need_refr_text) {
        label->need_refr_text = true;
        lv_display_t * disp = lv_obj_get_display(obj);
        lv_display_add_event_cb(disp, update_layout_completed_cb, LV_EVENT_UPDATE_LAYOUT_COMPLETED, obj);
    }
}

static void update_layout_completed_cb(lv_event_t * e)
{
    LV_ASSERT(e != NULL);
    lv_obj_t * obj = lv_event_get_user_data(e);
    lv_label_t * label = (lv_label_t *)obj;

    lv_display_t * disp = lv_obj_get_display(obj);
    lv_display_remove_event_cb_with_user_data(disp, update_layout_completed_cb, obj);
    if(!label->need_refr_text) return;
    label->need_refr_text = false;
    lv_label_refr_text(obj);
}
''', '''    pending_add(label);
}

static void pending_add(lv_label_t * label)
{
    if(label->need_refr_text) return;
    label->need_refr_text = true;

    lv_display_t * disp = lv_obj_get_display(&label->obj);
    if(disp != pending_disp) {
        lv_display_add_event_cb(disp, update_layout_completed_cb, LV_EVENT_UPDATE_LAYOUT_COMPLETED, NULL);
        pending_disp = disp;
    }

    label->pending_prev = pending_tail;
    label->pending_next = NULL;
    if(pending_tail) pending_tail->pending_next = label;
    else pending_head = label;
    pending_tail = label;
    pending_count++;
}

static void pending_remove(lv_label_t * label)
{
    if(!label->need_refr_text) return;
    label->need_refr_text = false;

    if(label->pending_prev) label->pending_prev->pending_next = label->pending_next;
    else pending_head = label->pending_next;
    if(label->pending_next) label->pending_next->pending_prev = label->pending_prev;
    else pending_tail = label->pending_prev;
    label->pending_prev = NULL;
    label->pending_next = NULL;
    pending_count--;
}

static void update_layout_completed_cb(lv_event_t * e)
{
    LV_UNUSED(e);
    /*Labels that join while this runs wait for the next layout, and any of them
     *can be deleted by what the one before it sets off: only the head is held.*/
    for(uint32_t n = pending_count; n > 0 && pending_head; n--) {
        lv_label_t * label = pending_head;
        pending_remove(label);
        lv_label_refr_text(&label->obj);
    }
}
'''),
    # ---- which line of the language file a label holds
    (LABEL_H, 1, '''    uint8_t need_refr_text : 1;         /**< 1: Refresh text after layout update completion */
''', '''    uint8_t need_refr_text : 1;         /**< 1: Refresh text after layout update completion */
    uint16_t text_id;                   /* Sonix: what lv_label_text_id_cb said of the text, 0 for nothing */
'''),
    (LABEL_H, 1, '''/**********************
 * GLOBAL PROTOTYPES
 **********************/
''', '''/**********************
 * GLOBAL PROTOTYPES
 **********************/

/* Sonix: asked of every text a label is given (src/system/core/lang.c) */
extern uint16_t (*lv_label_text_id_cb)(const char * text);
'''),
    (LABEL_C, 1, '''static void set_text_internal(lv_obj_t * obj, const char * text)
{
    LV_ASSERT(obj != NULL);
    lv_label_t * label = (lv_label_t *)obj;
''', '''uint16_t (*lv_label_text_id_cb)(const char * text);

static void set_text_internal(lv_obj_t * obj, const char * text)
{
    LV_ASSERT(obj != NULL);
    lv_label_t * label = (lv_label_t *)obj;
    if(text && text != label->text) label->text_id = lv_label_text_id_cb ? lv_label_text_id_cb(text) : 0;
'''),
    (TEXTAREA_H, 1, '''    char * placeholder_txt;      /**< Place holder label. only visible if text is an empty string */
''', '''    char * placeholder_txt;      /**< Place holder label. only visible if text is an empty string */
    uint16_t placeholder_id;     /* Sonix: as a label's text_id */
'''),
    (TEXTAREA_C, 1, '''    const bool has_text = txt && txt[0] != '\\0';

    if(!has_text) {
        if(ta->placeholder_txt) {
''', '''    const bool has_text = txt && txt[0] != '\\0';
    ta->placeholder_id = has_text && lv_label_text_id_cb ? lv_label_text_id_cb(txt) : 0;

    if(!has_text) {
        if(ta->placeholder_txt) {
'''),
    # ---- what a page on the top layer covers
    (REFR_C, 1, '''    lv_obj_t * top_act_scr = NULL;
    lv_obj_t * top_prev_scr = NULL;

    /*Get the most top object which is not covered by others*/
''', '''    lv_obj_t * top_act_scr = NULL;
    lv_obj_t * top_prev_scr = NULL;

    /* Sonix: a page on the top layer that covers the whole area hides the
     * screens under it. Drawing starts from it, as it does from the topmost
     * covering object of a screen. */
    lv_obj_t * top_over = lv_refr_get_top_obj(&layer->_clip_area, lv_display_get_layer_top(disp_refr));
    if(top_over) {
        refr_obj_and_children(layer, top_over);
        refr_obj_and_children(layer, lv_display_get_layer_sys(disp_refr));
        LV_PROFILER_REFR_END;
        return;
    }

    /*Get the most top object which is not covered by others*/
'''),
    (REFR_C, 1, '''    if(top_act_scr == NULL && top_prev_scr == NULL) {
        refr_obj_and_children(layer, lv_display_get_layer_bottom(disp_refr));
''', '''    if(top_act_scr == NULL && top_prev_scr == NULL && !screens_cover(&layer->_clip_area)) {
        refr_obj_and_children(layer, lv_display_get_layer_bottom(disp_refr));
'''),
    (REFR_C, 1, '''static void refr_obj_and_children(lv_layer_t * layer, lv_obj_t * top_obj);
static uint32_t get_max_row(''', '''static void refr_obj_and_children(lv_layer_t * layer, lv_obj_t * top_obj);
static bool screens_cover(const lv_area_t * area);
static uint32_t get_max_row('''),
    # ---- what of a change is seen at all
    (OBJ_H, 1, '''/**********************
 * GLOBAL PROTOTYPES
 **********************/
''', '''/**********************
 * GLOBAL PROTOTYPES
 **********************/

/* Sonix: asked of every area an object wants repainted, on the glass and not hidden.
 * It may make the area smaller; false when nothing of it is seen. */
extern bool (*lv_obj_repaint_cb)(const lv_obj_t * obj, lv_area_t * area);
'''),
    (POS_C, 1, '''static lv_result_t invalidate_area_core(const lv_obj_t * obj, lv_area_t * area_tmp)
{
    if(!lv_obj_area_is_visible(obj, area_tmp)) return LV_RESULT_INVALID;
''', '''bool (*lv_obj_repaint_cb)(const lv_obj_t * obj, lv_area_t * area);

static lv_result_t invalidate_area_core(const lv_obj_t * obj, lv_area_t * area_tmp)
{
    if(!lv_obj_area_is_visible(obj, area_tmp)) return LV_RESULT_INVALID;
    if(lv_obj_repaint_cb && !lv_obj_repaint_cb(obj, area_tmp)) return LV_RESULT_INVALID;
'''),
    # ---- a picture that fills its place covers it
    (IMAGE_C, 1, '''        if(img->bitmap_mask_src) {
            info->res = LV_COVER_RES_NOT_COVER;
            return;
        }
    }
''', '''        if(img->bitmap_mask_src) {
            info->res = LV_COVER_RES_NOT_COVER;
            return;
        }

        /* Sonix: nothing above found a hole in it, and "not covered" is only the
         * object's own answer, which has no background to go by. An opaque
         * picture that is exactly its object -- as it is, square, from memory --
         * is one. */
        if(img->src_type == LV_IMAGE_SRC_VARIABLE && img->src != NULL &&
           (img->cf == LV_COLOR_FORMAT_RGB565 || img->cf == LV_COLOR_FORMAT_RGB888 || img->cf == LV_COLOR_FORMAT_XRGB8888) &&
           img->w == lv_obj_get_width(obj) && img->h == lv_obj_get_height(obj) &&
           img->scale_x == LV_SCALE_NONE && img->scale_y == LV_SCALE_NONE &&
           img->offset.x == 0 && img->offset.y == 0 && img->blend_mode == LV_BLEND_MODE_NORMAL &&
           lv_obj_get_style_radius_internal(obj, LV_PART_MAIN) == 0) {
            info->res = LV_COVER_RES_COVER;
        }
    }
'''),
    # ---- A8 as a white picture
    (IMG_C, 1, '''static void recolor_only(lv_draw_task_t * t, const lv_draw_image_dsc_t * draw_dsc,
                         const lv_image_decoder_dsc_t * decoder_dsc,
                         const lv_area_t * img_coords, const lv_area_t * clipped_img_area);
''', '''static lv_color_t a8_color(const lv_draw_image_dsc_t * draw_dsc);
static void recolor_only(lv_draw_task_t * t, const lv_draw_image_dsc_t * draw_dsc,
                         const lv_image_decoder_dsc_t * decoder_dsc,
                         const lv_area_t * img_coords, const lv_area_t * clipped_img_area);
'''),
    (IMG_C, 1, '''        blend_dsc.src_buf = NULL;
        blend_dsc.color = draw_dsc->recolor;
        blend_dsc.mask_res = LV_DRAW_SW_MASK_RES_CHANGED;
''', '''        blend_dsc.src_buf = NULL;
        blend_dsc.color = a8_color(draw_dsc);
        blend_dsc.mask_res = LV_DRAW_SW_MASK_RES_CHANGED;
'''),
    (IMG_C, 1, '''    if(cf == LV_COLOR_FORMAT_A8) {
        blend_dsc.src_buf = NULL;
        blend_dsc.color = draw_dsc->recolor;
    }
''', '''    if(cf == LV_COLOR_FORMAT_A8) {
        blend_dsc.src_buf = NULL;
        blend_dsc.color = a8_color(draw_dsc);
    }
'''),
    (IMG_C, 1, '''        blend_dsc.color = draw_dsc->recolor;
        do_recolor = false;
''', '''        blend_dsc.color = cf == LV_COLOR_FORMAT_A8 ? a8_color(draw_dsc) : draw_dsc->recolor;
        do_recolor = false;
'''),
    # ---- a line in one direction
    (BIDI_C, 1, '''static uint32_t get_txt_len(const char * txt, uint32_t max_len, uint32_t * byte_len);
''', '''static uint32_t get_txt_len(const char * txt, uint32_t max_len, uint32_t * byte_len);
static bool all_ltr(const char * txt, uint32_t len);
'''),
    (BIDI_C, 1, '''    if(base_dir == LV_BASE_DIR_AUTO) base_dir = lv_bidi_detect_base_dir(str_in);
    if(base_dir == LV_BASE_DIR_RTL) {
        wr = len;
''', '''    if(base_dir == LV_BASE_DIR_AUTO) base_dir = lv_bidi_detect_base_dir(str_in);
    if(base_dir == LV_BASE_DIR_LTR && all_ltr(str_in, len)) {
        if(str_out) lv_memcpy(str_out, str_in, len);
        if(pos_conv_out) fill_pos_conv(pos_conv_out, pos_conv_len, 0);
        return;
    }
    if(base_dir == LV_BASE_DIR_RTL) {
        wr = len;
'''),
    # ---- a text without Arabic
    (AP_C, 1, '''static uint32_t lv_ap_get_char_index(uint16_t c);
''', '''static uint32_t lv_ap_get_char_index(uint16_t c);
static bool no_arabic(const char * txt);
'''),
    (AP_C, 1, '''    txt_length = lv_text_get_encoded_length(txt);

    ch_enc = (uint32_t *)lv_malloc(sizeof(uint32_t) * (txt_length + 1));
    ch_fin = (uint32_t *)lv_malloc(sizeof(uint32_t) * (txt_length + 1));

    i = 0;
    j = 0;
    while(j < txt_length)
        ch_enc[j++] = lv_text_encoded_next(txt, &i);

    ch_enc[j] = 0;

    i = 0;
    j = 0;
    idx_previous''', '''    if(no_arabic(txt)) {
        if(txt != txt_out) lv_memcpy(txt_out, txt, lv_strlen(txt) + 1);
        return;
    }

    txt_length = lv_text_get_encoded_length(txt);

    ch_enc = (uint32_t *)lv_malloc(sizeof(uint32_t) * (txt_length + 1));
    ch_fin = (uint32_t *)lv_malloc(sizeof(uint32_t) * (txt_length + 1));

    i = 0;
    j = 0;
    while(j < txt_length)
        ch_enc[j++] = lv_text_encoded_next(txt, &i);

    ch_enc[j] = 0;

    i = 0;
    j = 0;
    idx_previous'''),
]

A8_BODY = '''
/* Sonix: an A8 image is a white one: untinted it stays white, and `recolor_opa`
 * says how far it is tinted, as it does for ARGB8888. */
static lv_color_t a8_color(const lv_draw_image_dsc_t * draw_dsc)
{
    if(draw_dsc->recolor_opa <= LV_OPA_MIN) return lv_color_white();
    if(draw_dsc->recolor_opa >= LV_OPA_MAX) return draw_dsc->recolor;
    return lv_color_mix(draw_dsc->recolor, lv_color_white(), draw_dsc->recolor_opa);
}
'''

SCREENS_BODY = '''
/* Sonix: whether the active and the previous screen, which slide side by side,
 * leave nothing of `area` to be seen between them. What each has of it must be
 * covered by it on its own: no transparency, no rounded corner. */
static bool screens_cover(const lv_area_t * area)
{
    lv_obj_t * act = lv_display_get_screen_active(disp_refr);
    lv_obj_t * prev = disp_refr->prev_scr;
    lv_area_t in_act, in_prev, rest[4];
    if(act == NULL || prev == NULL) return false;
    if(!lv_area_intersect(&in_act, area, &act->coords) || !lv_area_intersect(&in_prev, area, &prev->coords)) return false;
    if(lv_refr_get_top_obj(&in_act, act) == NULL || lv_refr_get_top_obj(&in_prev, prev) == NULL) return false;

    int8_t n = lv_area_diff(rest, area, &in_act);
    if(n <= 0) return false; /*the active screen alone was asked already*/
    for(int8_t i = 0; i < n; i++) {
        if(!lv_area_is_in(&rest[i], &in_prev, 0)) return false;
    }
    return true;
}
'''

BIDI_BODY = '''
/* Sonix: no byte of it can belong to a letter written from the right (Hebrew,
 * Arabic, their presentation forms) or to the mark that turns text round. */
static bool all_ltr(const char * txt, uint32_t len)
{
    for(uint32_t i = 0; i < len; i++) {
        uint8_t c = (uint8_t)txt[i];
        if(c < 0xD6) continue;
        if(c <= 0xE0 || c == 0xEF || c >= 0xF0) return false;
        if(c == 0xE2 && i + 2 < len && (uint8_t)txt[i + 1] == 0x80 && (uint8_t)txt[i + 2] == 0xAE) return false;
    }
    return true;
}
'''

AP_BODY = '''
/* Sonix: whole UTF-8 letters, none of them from U+0600 to U+06FF, where the letters
 * that change their shape and the vowels over them are. */
static bool no_arabic(const char * txt)
{
    const uint8_t * c = (const uint8_t *)txt;
    while(*c) {
        uint32_t more;
        if(*c < 0x80) {
            c++;
            continue;
        }
        if(*c >= 0xC2 && *c <= 0xDF) more = 1;
        else if(*c >= 0xE1 && *c <= 0xEF) more = 2;
        else if(*c >= 0xF1 && *c <= 0xF3) more = 3;
        else if(*c == 0xF0 && c[1] >= 0x90) more = 3;
        else return false;
        if(*c >= 0xD8 && *c <= 0xDB) return false;
        c++;
        while(more--) {
            if((*c++ & 0xC0) != 0x80) return false;
        }
    }
    return true;
}
'''

# Added at the end of a file.
BODIES = {IMG_C: A8_BODY, REFR_C: SCREENS_BODY, BIDI_C: BIDI_BODY, AP_C: AP_BODY}


def patched(name, text):
    for path, count, before, after in EDITS:
        if path != name:
            continue
        if after in text:
            assert text.count(after) == count, 'Applied twice: ' + name
            continue
        assert text.count(before) == count, 'Unsupported LVGL source: %s\n%s' % (name, before)
        text = text.replace(before, after)
    body = BODIES.get(name)
    if body and body not in text:
        text = text.rstrip('\n') + '\n' + body
    return text


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('lvgl', type=Path)
    args = parser.parse_args()
    changed = {}
    for name in dict.fromkeys(e[0] for e in EDITS):
        path = args.lvgl / name
        before = path.read_text(encoding='utf-8')
        after = patched(name, before)
        if before != after:
            changed[path] = after
    for path, text in changed.items():  # only once every file is known to fit
        path.write_text(text, encoding='utf-8', newline='\n')
    print('ok')
