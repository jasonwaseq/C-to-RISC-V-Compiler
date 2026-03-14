int add(int a, int b) {
    return a + b;
}

int main() {
    int i = 0;
    int acc = 0;

    while (i < 6) {
        acc = add(acc, i);
        i = i + 1;
    }

    return acc;
}
