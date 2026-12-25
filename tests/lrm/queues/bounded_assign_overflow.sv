// 7.10.5: assigning a longer queue to a bounded one keeps the elements up to the
// bound and discards the rest, with a warning.
module top;
  int q[$] = {1, 2, 3, 4, 5};
  int b[$:2];

  initial begin
    b = q;
    $display("%0d: %0d %0d %0d", b.size(), b[0], b[1], b[2]);
  end
endmodule
