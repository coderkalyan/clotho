// A pure constraint is declared in an abstract class only.
module t;
  class A;
    rand bit [3:0] x;
    pure constraint c;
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
