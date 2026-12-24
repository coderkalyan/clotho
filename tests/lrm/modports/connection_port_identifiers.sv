// 25.5, 25.5.4: a module whose header names only the interface can use the port
// identifiers of the modport that its connection selects.
interface bus;
  logic [7:0] x = 8'h11, y = 8'h22;
  modport one (input .P(x));
  modport two (input .P(y));
endinterface

module show (bus p);
  logic [7:0] got;
  initial #1 got = p.P;
endmodule

module top;
  bus b();
  show u1(.p(b.one));
  show u2(.p(b.two));
  initial begin
    #2 $display("modport one: %h", u1.got);
    $display("modport two: %h", u2.got);
  end
endmodule
