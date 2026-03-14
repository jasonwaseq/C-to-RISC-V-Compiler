int main() {
    int a = 1;
    int b = 0;
    int c = 2;

    if ((a && b) || c) {
        return 7;
    }
    return 3;
}
