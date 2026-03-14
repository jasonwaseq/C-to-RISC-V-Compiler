int counter = 5;
int table[4];

int inc() {
  counter = counter + 1;
  return counter;
}

int main() {
  table[0] = counter;
  table[1] = inc();
  return table[1];
}

