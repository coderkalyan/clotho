// 6.20.4: a parameter declared in a generate block is a local parameter.
module m;
  if (1) begin : g
    parameter int G = 5;
  end
endmodule
module top;
  m u();
  defparam u.g.G = 9;
endmodule
