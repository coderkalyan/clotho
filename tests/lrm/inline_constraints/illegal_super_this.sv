// `this` in the block of super.randomize() is of the class of the handle, super's, which has
// no y (18.7, 18.7.1).
module t;
  class A;
    rand int x;
  endclass
  class B extends A;
    rand int y;
    function int f();
      return super.randomize() with { this.y == 1; };
    endfunction
  endclass
  B b;
  initial begin
    b = new;
    $display("%0d", b.f());
  end
endmodule
