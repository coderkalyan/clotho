// A constraint specified as initial does not override an inherited one.
module t;
  class B;
    rand bit [3:0] x;
    constraint c { x < 9; }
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
