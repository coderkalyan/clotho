// A distribution has at most one default.
module t;
  class C;
    rand bit [3:0] x;
    constraint c { x dist {1 := 3, default :/ 1, default :/ 2}; }
  endclass

  C c;
  initial begin
    c = new;
    $display("%0d", c.randomize());
  end
endmodule
