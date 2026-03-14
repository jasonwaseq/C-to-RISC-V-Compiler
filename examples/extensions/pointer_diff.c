int main() {
  int arr[8];
  int* p = &arr[6];
  int* q = &arr[2];
  return p - q;
}

