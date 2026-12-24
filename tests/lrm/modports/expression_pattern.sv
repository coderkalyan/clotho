// 25.5.4: a port can be an assignment pattern expression, whose type is the one
// that prefixes the pattern.
interface bus;
  typedef struct {
    logic [7:0] f;
    logic [3:0] g;
  } pair_t;
  logic [7:0] x = 8'h12;
  logic [3:0] y = 4'h3;
  modport mp (input .P(pair_t'{x, y}));
endinterface

module show (bus.mp p);
  initial #1 $display("f=%h g=%h", p.P.f, p.P.g);
endmodule

module top;
  bus b();
  show u(.p(b));
endmodule
