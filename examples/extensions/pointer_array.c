int main() {
  int arr[4];
  int* p;

  arr[0] = 10;
  arr[1] = 20;
  p = &arr[0];
  arr[2] = p[1] + *p;

  return arr[2];
}

