// 25.5.4, 11.4.12: a port that is a concatenation is one packed vector, and a
// select of the port can cover bits of two elements.
interface bus;
  logic [3:0] hi = 4'b1010;
  logic [7:0] lo = 8'b1100_0000;
  modport mp (input .P({hi, lo}));
endinterface

module show (bus.mp p);
  initial #1 $display("all=%b middle=%b", p.P, p.P[9:6]);
endmodule

module top;
  bus b();
  show u(.p(b));
endmodule
