// Nonblocking: a zero or negative count updates as an NBA of the same time step.
module t;
  bit clk = 0;
  int unsigned uz = 0;
  int sz = 0;
  logic signed [3:0] neg = -4'sd2;
  int a = 1, b = 1, c = 1;
  logic [3:0] p = 4'h1, q = 4'h1;
  initial begin
    a <= repeat (0) @(posedge clk) 2;
    b <= repeat (uz) @(posedge clk) 2;
    c <= repeat (sz) @(posedge clk) 2;
    {p, q} <= repeat (neg) @(posedge clk) 8'h23;
    #0 $display("inactive %0d %0d %0d %h %h", a, b, c, p, q);
    #1 $display("literal zero %0d", a);
    $display("unsigned zero %0d", b);
    $display("signed zero %0d", c);
    $display("negative concat %h %h", p, q);
  end
endmodule
