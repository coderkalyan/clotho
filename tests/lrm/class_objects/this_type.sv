// 8.11, 6.23: type(this) is the type of the enclosing class, also in a static
// method.
class C;
  int x = 4;
  static function type(this) make();
    make = new;
  endfunction
endclass

module top;
  C c;
  initial begin
    c = C::make();
    $display("x %0d", c.x);
  end
endmodule
