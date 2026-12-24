// 25.5.4, 10.9: an output port can be an assignment pattern expression; writing it
// writes each of its elements.
interface bus;
  typedef logic [3:0] two_t [2];
  logic [3:0] a, b;
  modport mp (output .P(two_t'{a, b}));
endinterface

module drive (bus.mp p);
  initial #1 p.P = '{4'd1, 4'd2};
endmodule

module top;
  bus i();
  drive u(.p(i));
  initial #2 $display("a=%0d b=%0d", i.a, i.b);
endmodule
