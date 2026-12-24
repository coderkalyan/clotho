// 10.9.1: a type key that matches no subarray descends into each of them.
module top;
  int m [2][2];
  initial begin
    m = '{int:4};
    $display("%0d %0d %0d %0d", m[0][0], m[0][1], m[1][0], m[1][1]);
  end
endmodule
