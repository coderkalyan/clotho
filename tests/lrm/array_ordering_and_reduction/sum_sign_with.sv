// 7.12.3, 10.7: the result is signed as the with expression is: 15+14 is 13 in 4 unsigned bits.
module top;
  logic signed [3:0] a[] = '{-4'sd1, -4'sd2};
  int y;
  initial begin
    y = a.sum() with (unsigned'(item));
    $display("y=%0d", y);
  end
endmodule
