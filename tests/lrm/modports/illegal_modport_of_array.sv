// 23.6, 25.5: a modport name is hierarchical from an interface instance, so an
// array of instances needs an index before it.
interface bus;
  logic [7:0] v = 8'h11;
  modport mp (input v);
endinterface

module show (bus p [0:1]);
  initial #1 $display("%h %h", p[0].v, p[1].v);
endmodule

module top;
  bus arr [0:1] ();
  show u1(.p(arr));
  show u2(.p(arr.mp)); // illegal
endmodule
