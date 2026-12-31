// A soft constraint cannot refer to a randc variable, not even next to a rand variable.
module t;
  class C;
    rand bit [1:0] x;
    randc bit [1:0] y;
    constraint c { soft x == y; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
