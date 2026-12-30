// An argument of super.randomize() is looked up in the base class only (18.11).
module t;
  class A;
    rand int x;
  endclass
  class B extends A;
    rand int y;
    function int f();
      return super.randomize(y);
    endfunction
  endclass
  B b;
  initial begin
    b = new;
    $display("%0d", b.f());
  end
endmodule
