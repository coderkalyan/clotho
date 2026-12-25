// 10.10: the elements of an unpacked array concatenation beyond the bound of the
// target queue are ignored, with a warning.
module top;
  int b[$:2] = {1, 2, 3};

  initial begin
    b = {8, 9, b};
    $display("%0d: %0d %0d %0d", b.size(), b[0], b[1], b[2]);
  end
endmodule
