// A distribution has at least one item.
module t;
  class C;
    rand bit [3:0] x;
    constraint c { x dist {}; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
