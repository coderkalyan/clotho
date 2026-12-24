module test;
  typedef struct {
    bit isfloat;
    union { int i; shortreal f; } n;
  } num_t;
  num_t a, b;

  initial begin
    a.isfloat = 1'b1;
    a.n.f = 0.5;
    b = a;
    a.n.f = 4.0;
    $display("a %0d %0.2f", a.isfloat, a.n.f);
    $display("b %0d %0.2f", b.isfloat, b.n.f);
  end
endmodule
