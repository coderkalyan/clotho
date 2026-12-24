// 25.5.4: an edge of a port is an edge of the value of its expression, not of
// the variable the expression reads.
interface bus;
  logic clk = 1;
  modport mp (input .n(~clk));
endinterface

module watch (bus.mp p);
  always @(posedge p.n) $display("posedge at %0d", $time);
endmodule

module top;
  bus b();
  watch u(.p(b));
  initial begin
    #5 b.clk = 0;
    #5 b.clk = 1;
    #5 b.clk = 0;
    #5 b.clk = 1;
  end
endmodule
