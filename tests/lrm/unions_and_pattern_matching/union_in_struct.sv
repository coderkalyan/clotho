module test;
  typedef struct {
    bit isbyte;
    union { int i; byte b; } n;
  } num_t;
  num_t a, b;

  initial begin
    a.isbyte = 1'b1;
    a.n.b = 8'd7;
    b.isbyte = 1'b0;
    b.n.i = 1200;
    $display("a %0d %0d", a.isbyte, a.n.b);
    $display("b %0d %0d", b.isbyte, b.n.i);
    b = a;
    a.n.b = 8'd9;
    $display("b %0d %0d", b.isbyte, b.n.b);
  end
endmodule
