// 25.5.4: writing an output port that is a concatenation writes each element,
// the first one from the most significant bits.
interface bus;
  logic [3:0] hi;
  logic [7:0] lo;
  modport mp (output .P({hi, lo}));
endinterface

module drive (bus.mp p);
  initial #1 p.P = 12'habc;
endmodule

module top;
  bus b();
  drive u(.p(b));
  initial #2 $display("hi=%h lo=%h", b.hi, b.lo);
endmodule
