// 23.10.1: a defparam in a generate block may set a parameter inside the same block instance.
module leaf;
  parameter int P = 0;
  parameter int Q = 0;
endmodule
module top;
  for (genvar i = 0; i < 3; i++) begin : g
    leaf u();
    defparam u.P = i * 10 + 1;
    defparam g[i].u.Q = i + 5;
  end
  initial begin
    $display("%0d %0d", g[0].u.P, g[0].u.Q);
    $display("%0d %0d", g[1].u.P, g[1].u.Q);
    $display("%0d %0d", g[2].u.P, g[2].u.Q);
  end
endmodule
