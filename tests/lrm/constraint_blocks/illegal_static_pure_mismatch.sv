// A constraint that overrides a static pure constraint is static too.
module t;
  virtual class A;
    rand bit [3:0] x;
    pure static constraint c;
  endclass

  class D extends A;
    constraint c { x < 9; }
  endclass

  D d;
  initial begin
    d = new;
    $display("%0d", d.randomize());
  end
endmodule
