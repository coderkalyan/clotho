// 25.5: the names in a modport expression are also limited to the interface that
// declares the modport, though the enclosing scope is otherwise visible there.
interface outer;
  logic [7:0] x = 8'h11;
  interface inner;
    logic [7:0] a = 8'h22;
    modport good (input .P(a));
    modport bad (input .P(a & x)); // illegal
  endinterface
  inner i();
endinterface

module show (interface.good p);
  initial #1 $display("%h", p.P);
endmodule

module top;
  outer o();
  show u(.p(o.i));
endmodule
