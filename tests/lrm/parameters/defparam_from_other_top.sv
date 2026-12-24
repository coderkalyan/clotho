// 23.10.1: a defparam list in one top-level module sets parameters in the hierarchy of another.
module top;
  vdff m1();
  vdff m2();
  initial begin
    $display("%0d %0d", m1.size, m1.delay);
    $display("%0d %0d", m2.size, m2.delay);
  end
endmodule
module vdff;
  parameter size = 1, delay = 1;
endmodule
module annotate;
  defparam
    top.m1.size = 5,
    top.m1.delay = 10,
    top.m2.size = 10,
    top.m2.delay = 20;
endmodule
