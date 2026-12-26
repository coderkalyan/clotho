// A non-abstract class implements every pure constraint that it inherits.
module t;
  virtual class A;
    rand bit [3:0] x;
    pure constraint c;
  endclass

  class D extends A;
  endclass

  D d;
  initial begin
    d = new;
    $display("%0d", d.randomize());
  end
endmodule
