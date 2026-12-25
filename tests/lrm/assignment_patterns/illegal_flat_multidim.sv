// 5.11: unlike in C, the nesting of braces shall follow the number of dimensions.
module top;
  int m [2][2];
  initial begin
    m = '{1, 2, 3, 4};
    $display("%0d %0d", m[0][0], m[1][1]);
  end
endmodule
