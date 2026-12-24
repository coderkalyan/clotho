// 25.5.4: a port expression is not an assignment-like context, so an assignment
// pattern without a type prefix cannot be one.
interface bus;
  typedef struct {
    logic [7:0] f;
    logic [3:0] g;
  } pair_t;
  logic [7:0] x = 8'h12;
  logic [3:0] y = 4'h3;
  modport typed (input .P(pair_t'{x, y}));
  modport untyped (input .P('{x, y})); // illegal
endinterface

module show (bus.typed p);
  initial #1 $display("f=%h g=%h", p.P.f, p.P.g);
endmodule

module top;
  bus b();
  show u(.p(b));
endmodule
