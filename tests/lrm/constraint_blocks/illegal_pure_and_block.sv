// A class with a pure constraint has no constraint block of the same name.
module t;
  virtual class A;
    rand bit [3:0] x;
    pure constraint c;
    constraint c { x < 9; }
  endclass

  class D extends A;
    constraint c { x > 2; }
  endclass

  D d;
  initial begin
    d = new;
    $display("%0d", d.randomize());
  end
endmodule
