// 6.20.2: a value may use package parameters, enum names, local parameters and genvars.
package p;
  parameter int K = 3;
  typedef enum {E0, E7 = 7} e_t;
endpackage
module leaf #(parameter int V = 0);
endmodule
module top;
  localparam int L = p::K + p::E7;
  for (genvar i = 0; i < 2; i++) begin : g
    localparam int S = L * 10 + i;
    leaf #(.V(S + 100 * i)) u();
  end
  leaf #(p::E7) e();
  initial begin
    $display("%0d", L);
    $display("%0d %0d", g[0].u.V, g[1].u.V);
    $display("%0d", e.V);
  end
endmodule
