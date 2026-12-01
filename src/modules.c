void files_register(void);
void user32_register(void);
void misc_register(void);
void ddraw_register(void);
void dinput_register(void);
void mss32_register(void);

void modules_register_all(void) {
    files_register();
    user32_register();
    misc_register();
    ddraw_register();
    dinput_register();
    mss32_register();
}