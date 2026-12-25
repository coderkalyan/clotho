module test;
  typedef union packed { int i; bit [31:0] b; } plain_t;
  typedef union packed signed { bit [31:0] b; int i; } signed_t;
  plain_t p;
  signed_t s;

  initial begin
    p.i = -1;
    s.i = -1;
    $display("plain whole %b int %b", p < 0, p.i < 0);
    $display("signed whole %b bits %b", s < 0, s.b < 0);
  end
endmodule
