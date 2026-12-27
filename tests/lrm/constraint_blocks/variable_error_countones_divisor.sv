// The variable case of const_error_countones_divisor: randomize() returns 0 with a report, and y keeps 9.
module t;
  class B;
    rand bit [3:0] y;
    int zero = 0;
    constraint c { $countones(5 / zero) == 0; }
  endclass

  initial begin
    B b = new;
    int r;
    b.y = 9;
    r = b.randomize();
    $display("%0d %0d", r, b.y);
  end
endmodule
