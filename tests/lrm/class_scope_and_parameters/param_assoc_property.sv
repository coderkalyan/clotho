// 8.25, 6.20.3, 7.8: a property whose type parameter is an associative array works as one,
// in an object made by a static initializer as in any other, and each object has its own.
class C #(type T = int);
  static C#(T) inst = get();
  T val;
  static function C#(T) get();
    if (inst == null) inst = new;
    return inst;
  endfunction
endclass

module t;
  typedef int assoc_t [string];
  C#(assoc_t) a, b, other;
  initial begin
    a = C#(assoc_t)::get();
    a.val["x"] = 3;
    a.val["y"] = 4;
    b = C#(assoc_t)::get();
    $display("same object %0d", a == b);
    $display("entries %0d: %0d %0d", b.val.num(), b.val["x"], b.val["y"]);
    other = new;
    $display("other object %0d", other.val.num());
  end
endmodule
