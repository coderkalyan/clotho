// An ordering is an item of the constraint block and cannot be under a condition.
module t;
  class C;
    rand bit [3:0] x, y;
    bit m;
    constraint c { x >= y; }
    constraint order { if (m) solve x before y; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
