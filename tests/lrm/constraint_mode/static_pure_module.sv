// A's constraint s is pure static, so A::s names no block, even from a module with no object: illegal (LRM 8.23,
// 18.5.10).
virtual class A;
  rand int x;
  pure static constraint s;
endclass

class D extends A;
  static constraint s { x == 2; }
endclass

module top;
  initial begin
    A::s.constraint_mode(0);
    $finish;
  end
endmodule
