// 9.2.2.2.1 c): an identifier that appears only in a delay is not in the list.
// 9.2.2.2: a nonblocking assignment with a delay is allowed in always_comb.
module top;
  int a, y;
  int d = 2;

  always_comb begin
    y <= #(d) a;
    if ($time > 0) $display("run at %0d", $time);
  end

  initial begin
    #5 d = 4;
    #5 a = 7;
    #3 $display("at %0d: y=%0d", $time, y);
    #2 $display("at %0d: y=%0d", $time, y);
  end
endmodule
