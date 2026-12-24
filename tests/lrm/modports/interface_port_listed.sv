// 25.5.1: a modport can list a port of the interface as well as an item
// declared in its body.
interface bus (input logic clk);
  logic [7:0] d, q;
  modport flop (input clk, d, output q);
endinterface

module register (bus.flop p);
  always_ff @(posedge p.clk) p.q <= p.d;
endmodule

module top;
  logic clk = 0;
  bus b(.clk(clk));
  register u(.p(b));
  initial begin
    #1 b.d = 8'h5a;
    #3 $display("before the edge %h", b.q);
    #1 clk = 1;
    #1 $display("after the edge %h", b.q);
  end
endmodule
