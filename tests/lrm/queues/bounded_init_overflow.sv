// 7.10.5, 10.10: an initial value longer than the bound keeps the elements up to the
// bound, with a warning.
module top;
  int a[$:2] = '{1, 2, 3, 4, 5};
  int b[$:2] = {1, 2, 3, 4, 5};

  initial begin
    $display("pattern %0d: %0d %0d %0d", a.size(), a[0], a[1], a[2]);
    $display("concatenation %0d: %0d %0d %0d", b.size(), b[0], b[1], b[2]);
  end
endmodule
