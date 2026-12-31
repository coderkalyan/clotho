// disable soft takes one variable. Unlike solve ... before, it has no list.
module t;
  class C;
    rand bit [1:0] x, y;
    constraint a { soft x == 1; soft y == 1; }
    constraint b { disable soft x, y; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
