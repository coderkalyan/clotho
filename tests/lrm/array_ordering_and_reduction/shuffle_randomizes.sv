// 7.12.2: shuffle() randomizes the order and keeps every element, repeated ones too.
// If every order is equally likely, one of the first two lines is 0 with probability 2**50/100!.
module top;
  int original[100], a[100], b[100];
  initial begin
    foreach (original[i]) original[i] = i / 2;
    a = original;
    b = original;
    a.shuffle();
    b.shuffle();
    $display("order changed: %0d", a != original);
    $display("two shuffles differ: %0d", a != b);
    a.sort();
    $display("sorted back: %0d", a == original);
  end
endmodule
