// 7.2.2, 10.3.2: a default member value belongs to the type and is not an
// initializer of the variable, so the member can have a continuous assignment.
module t;
  struct {
    int a = 5;
    int b = 6;
  } s;
  int x;

  assign s.a = x;

  initial begin
    x = 7;
    #1 $display("driven %0d", s.a);
    $display("not driven %0d", s.b);
  end
endmodule
