// A randc variable is not allowed in an ordering, even where it would be solved first anyway.
module t;
  class C;
    randc bit [1:0] x;
    rand bit [1:0] y;
    constraint c { solve x before y; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
