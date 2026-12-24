// 23.10.4.1: a defparam is applied before the parameter is used to override another further down.
module leaf;
  parameter int W = 0;
endmodule
module mid;
  parameter int W = 2;
  leaf #(.W(W * 2)) l();
endmodule
module top;
  mid m();
  defparam m.W = 8;
  initial $display("%0d %0d", m.W, m.l.W);
endmodule
