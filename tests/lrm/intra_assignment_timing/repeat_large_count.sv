// -3 in an unsigned variable is a large count, and so is 2**32: all are still waiting.
module t;
  bit clk = 0;
  int unsigned u = -3;
  bit [32:0] w = 33'h1_0000_0000;
  byte unsigned c = 8'hfd;
  int a = 1, b = 1, q = 1;
  initial a = repeat (u) @(posedge clk) 2;
  initial b = repeat (w) @(posedge clk) 2;
  initial q <= repeat (c) @(posedge clk) 2;
  initial begin
    repeat (6) #1 clk = ~clk;
    #1 $display("blocking unsigned %0d", a);
    $display("blocking 33-bit %0d", b);
    $display("nonblocking unsigned byte %0d", q);
  end
endmodule
