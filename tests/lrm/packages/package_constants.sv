// 6.20.2, 6.20.3, 13.4.3: package parameters, types and functions serve in constant expressions.
package p;
  parameter int BASE = 4;
  localparam int DOUBLE = BASE * 2;
  parameter type word_t = logic [BASE-1:0];
  function automatic int mask(int n);
    return (1 << n) - 1;
  endfunction
endpackage

module sized #(parameter int N = p::DOUBLE) (input logic [p::BASE-1:0] i);
  localparam int MASK = p::mask(N);
  p::word_t w;
  initial begin
    #1;
    $display("default %0d", N);
    $display("port width %0d", $bits(i));
    $display("type width %0d", $bits(w));
    $display("function %0d", MASK);
  end
  if (p::DOUBLE == 8) begin : g
    initial #2 $display("generated");
  end
endmodule

module top;
  sized u(.i(4'd0));
endmodule
