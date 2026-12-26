// A soft constraint is not specified for a randc variable.
module t;
  class C;
    randc bit [1:0] x;
    constraint c { soft x == 2; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
