// A randc variable is not a member of a unique group.
module t;
  class C;
    randc bit [1:0] x;
    rand bit [1:0] y;
    constraint c { unique {x, y}; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
