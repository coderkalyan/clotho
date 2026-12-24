// 7.12.2: a with clause on shuffle() is a compiler error.
module top;
  int original[100], a[100], b[100];
  initial begin
    foreach (original[i]) original[i] = i / 2;
    a = original;
    b = original;
    a.shuffle() with (item);
    b.shuffle();
    $display("order changed: %0d", a != original);
    $display("two shuffles differ: %0d", a != b);
    a.sort();
    $display("sorted back: %0d", a == original);
  end
endmodule
