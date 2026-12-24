// 10.8: each part of a mintypmax expression on the right-hand side can be a pattern. The parts are
// equal, so the choice of delay mode does not show.
module top;
  int a [2];
  initial begin
    a = ('{1, 2} : '{1, 2} : '{1, 2});
    $display("%0d %0d", a[0], a[1]);
  end
endmodule
