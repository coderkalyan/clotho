// Implementing a pure constraint overrides it, so the constraint cannot be initial.
module t;
  virtual class B;
    rand bit [3:0] x;
    pure constraint c;
  endclass

  class D extends B;
    constraint :initial c { x > 2; }
  endclass

  D d;
  initial begin
    d = new;
    $display("%0d", d.randomize());
  end
endmodule
