// 23.10.4.1: a defparam in a sibling instance is applied before generate constructs are elaborated.
module dut;
  parameter int N = 1;
  logic [N-1:0] hit;
  for (genvar i = 0; i < N; i++) begin : g
    assign hit[i] = 1'b1;
  end
endmodule
module top;
  dut u();
  ctl c();
  initial #1 $display("%b", u.hit);
endmodule
module ctl;
  defparam top.u.N = 3;
endmodule
