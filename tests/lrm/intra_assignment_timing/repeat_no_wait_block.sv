// Blocking: a zero, negative or unknown count waits for no event at all.
module t;
  bit clk = 0;
  int zero = 0;
  logic signed [3:0] neg = -4'sd3;
  logic [1:0] x = 2'bxx, z = 2'bzz;
  logic [3:0] part = 4'b1x00;
  int a = 1, b = 1, c = 1, d = 1, e = 1;
  initial a = repeat (zero) @(posedge clk) 2;
  initial b = repeat (neg) @(posedge clk) 2;
  initial c = repeat (x) @(posedge clk) 2;
  initial d = repeat (z) @(posedge clk) 2;
  initial e = repeat (part) @(posedge clk) 2;
  initial begin
    #1 $display("zero %0d", a);
    $display("negative %0d", b);
    $display("x %0d", c);
    $display("z %0d", d);
    $display("partly x %0d", e);
  end
endmodule
