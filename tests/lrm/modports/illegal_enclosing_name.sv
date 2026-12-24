// 25.5: a modport cannot list an item of an enclosing interface.
interface outer;
  logic [7:0] x = 8'h11;
  interface inner;
    logic [7:0] a = 8'h22;
    modport good (input a);
    modport bad (input a, x); // illegal
  endinterface
  inner i();
endinterface

module show (interface.good p);
  initial #1 $display("%h", p.a);
endmodule

module top;
  outer o();
  show u(.p(o.i));
endmodule
