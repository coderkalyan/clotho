// 25.5: a modport expression cannot use a constant of an enclosing interface,
// though it can use one of its own interface.
interface outer;
  localparam int FAR = 3;
  interface inner;
    localparam int NEAR = 3;
    logic [7:0] r = 8'hab;
    modport good (input .P(r[NEAR:0]));
    modport bad (input .P(r[FAR:0])); // illegal
  endinterface
  inner i();
endinterface

module show (interface.good p);
  initial #1 $display("%b", p.P);
endmodule

module top;
  outer o();
  show u(.p(o.i));
endmodule
