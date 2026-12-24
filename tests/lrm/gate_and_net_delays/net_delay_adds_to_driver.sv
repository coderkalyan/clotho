// 28.16, 10.3.3: a net delay counts from the change of the driver, after the delay of the
// gate or continuous assignment that drives it.
module top;
  logic a = 0, b = 0;
  wire #10 w, v;
  buf #3 g(w, a);
  assign #3 v = b;
  always @(w) if ($time >= 100) $display("%0d gate=%b", $time, w);
  always @(v) if ($time >= 100) $display("%0d assign=%b", $time, v);
  initial begin
    #100 a = 1;
    #40 b = 1;
    #40 $finish;
  end
endmodule
