// A static method has no object, so local:: cannot name a property of one, though the
// object randomized has the property (8.10, 18.7.1).
module t;
  class C;
    rand int x;
    static function int f(C o);
      return o.randomize() with { x == local::x; };
    endfunction
  endclass
  C c;
  initial begin
    c = new;
    $display("%0d", C::f(c));
  end
endmodule
