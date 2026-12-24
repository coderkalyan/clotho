// 23.10.4.1: a defparam whose target is in a generate block waits until the block is elaborated.
module leaf;
  parameter int P = 0;
endmodule
module mid;
  parameter int N = 1;
  for (genvar i = 0; i < N; i++) begin : g
    leaf u();
  end
  if (1) begin : c
    if (1) begin : d
      leaf u();
    end
  end
endmodule
module top;
  mid m();
  defparam m.g[1].u.P = 5;
  defparam m.c.d.u.P = 6;
  defparam m.N = 2;
  initial begin
    $display("loop %0d %0d", m.g[0].u.P, m.g[1].u.P);
    $display("nested if %0d", m.c.d.u.P);
  end
endmodule
