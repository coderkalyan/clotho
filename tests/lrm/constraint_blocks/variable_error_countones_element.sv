// The variable case of const_error_countones_element: randomize() returns 0 with a report, and y keeps 9.
module t;
  class B;
    rand bit [3:0] y;
    logic [3:0] xtab[2] = '{4'd3, 4'bxxx1};
    constraint c { $countones(xtab[1]) == 1; }
  endclass

  initial begin
    B b = new;
    int r;
    b.y = 9;
    r = b.randomize();
    $display("%0d %0d", r, b.y);
  end
endmodule
