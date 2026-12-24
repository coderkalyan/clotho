// 8.25, 8.27: a class declared forward can be the type argument of its own base class.
typedef class D;

class Single #(type T);
  static T inst;
  static function T get();
    if (inst == null) inst = new;
    return inst;
  endfunction
endclass

class D extends Single #(D);
  int v = 4;
endclass

module t;
  D a, b;
  initial begin
    a = D::get();
    $display("%0d", a.v);
    a.v = 9;
    b = Single#(D)::get();
    $display("%0d %0d", b.v, a == b);
  end
endmodule
