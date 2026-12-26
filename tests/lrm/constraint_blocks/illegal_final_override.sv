// No class further down the hierarchy can replace a final constraint.
module t;
  class A;
    rand bit [3:0] x;
    constraint :final c { x < 9; }
  endclass

  class B extends A;
  endclass

  class D extends B;
    constraint c { x > 2; }
  endclass

  D d;
  initial begin
    d = new;
    $display("%0d", d.randomize());
  end
endmodule
