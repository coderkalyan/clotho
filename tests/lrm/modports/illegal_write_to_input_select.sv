// 25.5.4, 23.3.3.2: an input stays read-only when it is a named expression, when
// only some of its bits are written, and in a nonblocking assignment.
interface bus;
  logic [7:0] q, v;
  modport mp (output .Q(q), input .P(v));
endinterface

module drive (bus.mp p);
  initial begin
    #1 p.Q[3:0] <= 4'h1;
    p.P[3:0] <= 4'h1; // illegal
  end
endmodule

module top;
  bus b();
  drive u(.p(b));
endmodule
