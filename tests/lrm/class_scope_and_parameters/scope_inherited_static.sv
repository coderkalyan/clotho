// 8.23, 8.13: a derived class name also scopes the inherited static elements.
class Base;
  static int count = 1;
  localparam int K = 4;
  typedef byte elem_t;
  static function int get();
    return count;
  endfunction
endclass

class Derived extends Base;
endclass

module t;
  initial begin
    Derived::count = 7;
    $display("property %0d", Base::count);
    $display("method %0d", Derived::get());
    $display("parameter %0d", Derived::K);
    $display("type %0d", $bits(Derived::elem_t));
  end
endmodule
