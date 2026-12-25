// 10.9.2: a type key does not set a member already set by name, though it is written later.
module top;
  struct { int a; int b; } s;
  initial begin
    s = '{a:5, int:3};
    $display("a=%0d b=%0d", s.a, s.b);
  end
endmodule
