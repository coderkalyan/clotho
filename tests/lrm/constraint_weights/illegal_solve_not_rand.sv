// Only rand variables can be ordered.
module t;
  class C;
    rand bit [3:0] x;
    bit [3:0] v;
    constraint c { x >= v; }
    constraint order { solve v before x; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
