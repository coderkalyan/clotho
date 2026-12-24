// 23.10.2.1: an ordered list may be empty or stop early; the remaining parameters keep their defaults.
module vdff;
  parameter size = 5, delay = 1;
endmodule
module top;
  vdff #(10, 15) a();
  vdff b();
  vdff #(10) d();
  vdff #() e();
  initial begin
    $display("%0d %0d", a.size, a.delay);
    $display("%0d %0d", b.size, b.delay);
    $display("%0d %0d", d.size, d.delay);
    $display("%0d %0d", e.size, e.delay);
  end
endmodule
