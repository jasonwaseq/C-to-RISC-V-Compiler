int main() {
  int i = 0;
  int sum = 0;

  for (i = 0; i < 5; i = i + 1) {
    if (i == 2) {
      continue;
    }
    sum = sum + i;
  }

  if (sum == 8) {
    return 0;
  }
  return 1;
}

