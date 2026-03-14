int add(int a, int b) {
    return a + b;
}

int main() {
    int i = 0;
    int sum = 0;
    for (i = 0; i < 5; i = i + 1) {
        if (i % 2 == 0) {
            sum = add(sum, i);
        } else {
            sum = sum + 1;
        }
    }
    return sum;
}
