// 25.5.2, 25.5.4, 10.4.2: two instances of a register form a pipeline through two
// modports of one interface. On an edge, the second samples what the first held
// before its nonblocking write.
interface bus (input logic clk);
  logic [7:0] d, q, z;
  modport s1 (input clk, d, output q);
  modport s2 (input clk, .d(q), output .q(z));
endinterface

module register (interface p);
  always @(posedge p.clk) p.q <= p.d;
endmodule

module top;
  logic clk = 0;
  bus b(.clk(clk));
  register r1(.p(b.s1));
  register r2(.p(b.s2));
  initial begin
    b.d = 8'h5a;
    #5 clk = 1;
    #1 $display("first edge: q=%h z=%h", b.q, b.z);
    clk = 0;
    b.d = 8'h3c;
    #5 clk = 1;
    #1 $display("second edge: q=%h z=%h", b.q, b.z);
  end
endmodule
