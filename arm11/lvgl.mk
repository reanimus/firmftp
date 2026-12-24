# Pinned minimal LVGL software renderer; retain source paths in object names.
LVGL_FILES := \
  libs/qrcode/qrcodegen.c \
  draw/snapshot/lv_snapshot.c \
  widgets/image/lv_image.c \
  themes/lv_theme.c draw/convert/lv_draw_buf_convert.c  core/lv_group.c \
  core/lv_obj.c \
  core/lv_obj_class.c \
  core/lv_obj_draw.c \
  core/lv_obj_event.c \
  core/lv_obj_id_builtin.c \
  core/lv_obj_pos.c \
  core/lv_obj_property.c \
  core/lv_obj_scroll.c \
  core/lv_obj_style.c \
  core/lv_obj_style_gen.c \
  core/lv_obj_tree.c \
  core/lv_observer.c \
  core/lv_refr.c \
  display/lv_display.c \
  draw/lv_draw.c \
  draw/lv_draw_3d.c \
  draw/lv_draw_arc.c \
  draw/lv_draw_blur.c \
  draw/lv_draw_buf.c \
  draw/lv_draw_image.c \
  draw/lv_draw_label.c \
  draw/lv_draw_line.c \
  draw/lv_draw_mask.c \
  draw/lv_draw_rect.c \
  draw/lv_draw_triangle.c \
  draw/lv_draw_utils.c \
  draw/lv_draw_vector.c \
  draw/sw/blend/arm2d/lv_blend_arm2d.c \
  draw/sw/blend/lv_draw_sw_blend.c \
  draw/sw/blend/lv_draw_sw_blend_to_a8.c \
  draw/sw/blend/lv_draw_sw_blend_to_al88.c \
  draw/sw/blend/lv_draw_sw_blend_to_argb8888.c \
  draw/sw/blend/lv_draw_sw_blend_to_argb8888_premultiplied.c \
  draw/sw/blend/lv_draw_sw_blend_to_i1.c \
  draw/sw/blend/lv_draw_sw_blend_to_l8.c \
  draw/sw/blend/lv_draw_sw_blend_to_rgb565.c \
  draw/sw/blend/lv_draw_sw_blend_to_rgb565_swapped.c \
  draw/sw/blend/lv_draw_sw_blend_to_rgb888.c \
  draw/sw/blend/neon/lv_draw_sw_blend_neon_to_rgb565.c \
  draw/sw/blend/neon/lv_draw_sw_blend_neon_to_rgb888.c \
  draw/sw/blend/riscv_v/lv_draw_sw_blend_riscv_v_to_rgb888.c \
  draw/sw/blend/sve2/lv_draw_sw_blend_sve2_to_rgb888.c \
  draw/sw/lv_draw_sw.c \
  draw/sw/lv_draw_sw_arc.c \
  draw/sw/lv_draw_sw_blur.c \
  draw/sw/lv_draw_sw_border.c \
  draw/sw/lv_draw_sw_box_shadow.c \
  draw/sw/lv_draw_sw_fill.c \
  draw/sw/lv_draw_sw_grad.c \
  draw/sw/lv_draw_sw_img.c \
  draw/sw/lv_draw_sw_letter.c \
  draw/sw/lv_draw_sw_line.c \
  draw/sw/lv_draw_sw_mask.c \
  draw/sw/lv_draw_sw_mask_rect.c \
  draw/sw/lv_draw_sw_transform.c \
  draw/sw/lv_draw_sw_triangle.c \
  draw/sw/lv_draw_sw_vector.c \
  font/binfont_loader/lv_binfont_loader.c \
  font/fmt_txt/lv_font_fmt_txt.c \
  font/font_manager/lv_font_manager.c \
  font/font_manager/lv_font_manager_recycle.c \
  font/freetype/lv_freetype.c \
  font/freetype/lv_freetype_glyph.c \
  font/freetype/lv_freetype_image.c \
  font/freetype/lv_freetype_outline.c \
  font/freetype/lv_ftsystem.c \
  font/imgfont/lv_imgfont.c \
  font/lv_font.c \
  font/lv_font_dejavu_16_persian_hebrew.c \
  font/lv_font_montserrat_10.c \
  font/lv_font_montserrat_12.c \
  font/lv_font_montserrat_14.c \
  font/lv_font_montserrat_16.c \
  font/lv_font_montserrat_20.c \
  font/lv_font_source_han_sans_sc_14_cjk.c \
  font/lv_font_source_han_sans_sc_16_cjk.c \
  font/lv_font_unscii_16.c \
  font/lv_font_unscii_8.c \
  font/tiny_ttf/lv_tiny_ttf.c \
  fs/lv_fs.c \
  fs/lv_fs_fatfs.c \
  fs/lv_fs_frogfs.c \
  fs/lv_fs_littlefs.c \
  fs/lv_fs_memfs.c \
  fs/lv_fs_posix.c \
  fs/lv_fs_stdio.c \
  fs/lv_fs_uefi.c \
  fs/lv_fs_win32.c \
  image/lv_bin_decoder.c \
  image/lv_bmp.c \
  image/lv_image_decoder.c \
  image/lv_libjpeg_turbo.c \
  image/lv_libpng.c \
  image/lv_libwebp.c \
  image/lv_lodepng.c \
  image/lv_tjpgd.c \
  image/svg/lv_svg.c \
  image/svg/lv_svg_decoder.c \
  image/svg/lv_svg_parser.c \
  image/svg/lv_svg_render.c \
  image/svg/lv_svg_token.c \
  indev/lv_gridnav.c \
  indev/lv_indev.c \
  indev/lv_indev_gesture.c \
  indev/lv_indev_scroll.c \
  layouts/flex/lv_flex.c \
  layouts/grid/lv_grid.c \
  layouts/lv_layout.c \
  lv_init.c \
  misc/cache/class/lv_cache_lru_ll.c \
  misc/cache/class/lv_cache_lru_rb.c \
  misc/cache/class/lv_cache_sc_da.c \
  misc/cache/instance/lv_image_cache.c \
  misc/cache/instance/lv_image_header_cache.c \
  misc/cache/lv_cache.c \
  misc/cache/lv_cache_entry.c \
  misc/lv_anim.c \
  misc/lv_anim_timeline.c \
  misc/lv_area.c \
  misc/lv_array.c \
  misc/lv_async.c \
  misc/lv_bidi.c \
  misc/lv_bidi_common.c \
  misc/lv_circle_buf.c \
  misc/lv_color.c \
  misc/lv_color_op.c \
  misc/lv_event.c \
  misc/lv_grad.c \
  misc/lv_iter.c \
  misc/lv_ll.c \
  misc/lv_lru.c \
  misc/lv_math.c \
  misc/lv_matrix.c \
  misc/lv_palette.c \
  misc/lv_pending.c \
  misc/lv_rb.c \
  misc/lv_style.c \
  misc/lv_style_gen.c \
  misc/lv_templ.c \
  misc/lv_text.c \
  misc/lv_text_ap.c \
  misc/lv_timer.c \
  misc/lv_tree.c \
  misc/lv_utils.c \
  osal/lv_os.c \
  osal/lv_os_none.c \
  stdlib/clib/lv_mem_core_clib.c \
  stdlib/clib/lv_sprintf_clib.c \
  stdlib/clib/lv_string_clib.c \
  stdlib/lv_mem.c \
  tick/lv_tick.c \
  widgets/spinner/lv_spinner.c \
  widgets/arc/lv_arc.c \
  widgets/slider/lv_slider.c \
  widgets/bar/lv_bar.c \
  widgets/button/lv_button.c \
  widgets/dropdown/lv_dropdown.c \
  widgets/switch/lv_switch.c \
  widgets/spinbox/lv_spinbox.c \
  widgets/keyboard/lv_keyboard.c \
  widgets/buttonmatrix/lv_buttonmatrix.c \
  widgets/textarea/lv_textarea.c \
  widgets/tabview/lv_tabview.c \
  widgets/label/lv_label.c
LVGL_OBJECTS := $(addprefix lvgl/,$(LVGL_FILES:.c=.o))

THORVG_FILES := libs/thorvg/tvgAccessor.cpp libs/thorvg/tvgAnimation.cpp libs/thorvg/tvgCanvas.cpp libs/thorvg/tvgCapi.cpp libs/thorvg/tvgCompressor.cpp libs/thorvg/tvgFill.cpp libs/thorvg/tvgGlCanvas.cpp libs/thorvg/tvgInitializer.cpp libs/thorvg/tvgLoader.cpp libs/thorvg/tvgMath.cpp libs/thorvg/tvgPaint.cpp libs/thorvg/tvgPicture.cpp libs/thorvg/tvgRawLoader.cpp libs/thorvg/tvgRender.cpp libs/thorvg/tvgSaver.cpp libs/thorvg/tvgScene.cpp libs/thorvg/tvgShape.cpp libs/thorvg/tvgStr.cpp libs/thorvg/tvgSwCanvas.cpp libs/thorvg/tvgSwFill.cpp libs/thorvg/tvgSwImage.cpp libs/thorvg/tvgSwMath.cpp libs/thorvg/tvgSwMemPool.cpp libs/thorvg/tvgSwPostEffect.cpp libs/thorvg/tvgSwRaster.cpp libs/thorvg/tvgSwRenderer.cpp libs/thorvg/tvgSwRle.cpp libs/thorvg/tvgSwShape.cpp libs/thorvg/tvgSwStroke.cpp libs/thorvg/tvgTaskScheduler.cpp libs/thorvg/tvgText.cpp libs/thorvg/tvgWgCanvas.cpp
THORVG_OBJECTS := $(addprefix lvgl/,$(THORVG_FILES:.cpp=.o))

libfirmftp_lvgl.a: $(LVGL_OBJECTS) $(THORVG_OBJECTS)
	@rm -f $@
	$(AR) rcs $@ $^

# The imported QR generator asserts that an unsigned enum is not negative.
# Relax that one diagnostic for that one object; nothing else is exempt.
lvgl/libs/qrcode/qrcodegen.o: CFLAGS += -Wno-type-limits

lvgl/%.o: ../../libraries/lvgl/src/%.c
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS) -fno-lto -D_POSIX_C_SOURCE=200809L -DLV_CONF_INCLUDE_SIMPLE -I../../libraries/lvgl -I../../libraries/lvgl/include -I../../libraries/lvgl/src -c $< -o $@

# Preserve object identity for the DSP section selectors under release LTO.
$(filter app_ui%.o app_diagnostics.o battery_guard.o event_log.o net_time.o service_log.o settings.o timezone.o,$(OFILES_SOURCES)): CFLAGS += -fno-lto

# ThorVG exceptions to the general 4 KiB frame limit, at their measured sizes
# so growth is still reported. The LZW coder's 32 KiB tables belong to a
# loader this image never links. The outline rasterizer's 18 KiB cell buffer
# runs once per map redraw on the 64 KiB application stack.
lvgl/libs/thorvg/tvgCompressor.o: CXXFLAGS += -Wframe-larger-than=40960
lvgl/libs/thorvg/tvgSwRle.o: CXXFLAGS += -Wframe-larger-than=18432

# Imported ThorVG keeps parameter names on interface stubs and disabled
# backends. Only that diagnostic is relaxed, as in the host suite; the
# rendering sources are not patched and every other warning stays an error.
lvgl/%.o: ../../libraries/lvgl/src/%.cpp
	@mkdir -p $(dir $@)
	$(CXX) $(filter-out -I%/libn3ds/include,$(CXXFLAGS)) -Wno-unused-parameter -fno-lto -DLV_CONF_INCLUDE_SIMPLE -I../../libraries/lvgl -I../../libraries/lvgl/include -I../../libraries/lvgl/src -c $< -o $@
