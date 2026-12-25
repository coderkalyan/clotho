// A pure constraint replaces the inherited one, which then no longer implements it.
module t;
  class A;
    rand bit [3:0] x;
    constraint c { x < 9; }
  endclass

  virtual class B extends A;
    pure constraint c;
  endclass

  class D extends B;
  endclass

  D d;
  initial begin
    d = new;
    $display("%0d", d.randomize());
  end
endmodule
