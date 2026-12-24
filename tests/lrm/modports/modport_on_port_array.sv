// 23.2.2.2 (Syntax 23-4), 25.5: a modport named in the header applies to every
// element of an array of interface ports.
interface bus;
  logic [7:0] x;
  modport mp (input .v(x));
endinterface

module show (bus.mp p [0:1]);
  initial #1 $display("%h %h", p[0].v, p[1].v);
endmodule

module top;
  bus b [0:1] ();
  show u(.p(b));
  initial begin
    b[0].x = 8'h10;
    b[1].x = 8'h21;
  end
endmodule
