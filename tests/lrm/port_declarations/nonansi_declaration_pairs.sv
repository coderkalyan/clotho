// The two declarations of a port agree if they select the bits by the same ranges and
// have the same unpacked dimensions, however these are written.
typedef logic [7:0] vec_t;
typedef struct packed { logic [3:0] hi; logic [3:0] lo; } pair_t;

module m(i, v, p, a);
  output [31:0] i;
  output [7:0] v;
  output [7:0] p;
  output [3:0] a [0:1];
  integer i;
  vec_t v;
  pair_t p;
  logic [3:0] a [2];
  initial begin
    i = -1;
    v = 8'h5a;
    p.hi = 4'h3;
    p.lo = 4'hc;
    a[0] = 4'h1;
    a[1] = 4'h2;
  end
endmodule

module top;
  wire [7:0] v, p;
  m u(.i(), .v(v), .p(p), .a());
  initial begin
    #1;
    $display("integer %0d", u.i);
    $display("typedef %h", v);
    $display("packed structure %h", p);
    $display("array size %h %h", u.a[0], u.a[1]);
  end
endmodule
