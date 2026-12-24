// 23.10.2.2: names may come in any order and be a subset; empty parentheses keep the default.
module vdff;
  parameter size = 5, delay = 1;
endmodule
module top;
  vdff #(.delay(15), .size(10)) a();
  vdff #(.delay(12)) b();
  vdff #(.delay( ), .size(10)) c();
  initial begin
    $display("%0d %0d", a.size, a.delay);
    $display("%0d %0d", b.size, b.delay);
    $display("%0d %0d", c.size, c.delay);
  end
endmodule
