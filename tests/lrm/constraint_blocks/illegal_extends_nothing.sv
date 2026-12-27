// A constraint specified as extends replaces one of a base class.
module t;
  class B;
    rand bit [3:0] x;
    constraint c { x < 9; }
  endclass

  class D extends B;
    constraint :extends other { x > 2; }
  endclass

  D d;
  initial begin
    d = new;
    $display("%0d", d.randomize());
  end
endmodule
