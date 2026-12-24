// 25.5.4: the expression of a port is optional.
interface bus;
  logic [7:0] v = 8'h66;
  modport mp (input .unused(), .P(v));
endinterface

module show (bus.mp p);
  initial #1 $display("P=%h", p.P);
endmodule

module top;
  bus b();
  show u(.p(b));
endmodule
