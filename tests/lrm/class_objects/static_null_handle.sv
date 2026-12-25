// 8.4, 8.9, 8.10: static members need no object, so they are accessible through
// a null handle.
class C;
  static int n = 5;
  static function int next();
    n = n + 1;
    return n;
  endfunction
endclass

module top;
  C p;
  initial begin
    $display("property %0d", p.n);
    $display("method %0d", p.next());
    p.n = 20;
    $display("written %0d", p.n);
    $display("still null %0d", p == null);
  end
endmodule
