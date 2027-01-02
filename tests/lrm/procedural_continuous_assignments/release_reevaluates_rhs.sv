// 10.6.2: a release of a continuously driven variable evaluates the right-hand side again.
// `$time` is no operand, so nothing else does here.
module top;
  logic [7:0] a = 0, u;
  assign u = a + $time;
  initial begin
    #10 force u = 99;
    #11 release u;        // 21
    #1  $display("%0d", u);
    #19 $display("%0d", u);
  end
endmodule
