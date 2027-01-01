// A member of that archive that nothing calls. It defines a name of the runtime's C API,
// so a link that takes it has two definitions.

int svSize(void) {
    return 0;
}
