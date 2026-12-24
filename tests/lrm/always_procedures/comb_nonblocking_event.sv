// 9.2.2.2.2: the event control within a nonblocking assignment does not block, so
// always_comb may contain it. The clause leaves this open; it is a ruling.
// 9.2.2.2.1 c): e, which appears only there, is not in the list.
module top;
  logic e = 0;
  int a = 5;
  int y;

  always_comb begin
    y <= @(e) a;
    if ($time > 0) $display("run at %0d", $time);
  end

  initial begin
    #1 $display("before e: y=%0d", y);
    e = 1;
    #1 $display("after e: y=%0d", y);
  end
endmodule
