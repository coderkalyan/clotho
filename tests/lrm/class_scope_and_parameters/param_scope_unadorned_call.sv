// 8.25.1: the unadorned name cannot prefix a static method call from outside either.
class C #(int p = 1);
  static function int f();
    return p;
  endfunction
endclass

module t;
  initial $display("%0d", C::f());
endmodule
