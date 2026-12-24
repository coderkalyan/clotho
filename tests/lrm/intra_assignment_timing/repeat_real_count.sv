// A real count is rounded to the nearest integer, halves away from zero.
module t;
  bit clk = 0;
  real neg = -1.4, up = 1.6, down = 2.4, half = 2.5;
  int a = 0, b = 0, c = 0, d = 0, e = 0, f = 0, g = 0;
  initial begin
    a <= repeat (neg) @(posedge clk) 1;
    b <= repeat (up) @(posedge clk) 1;
    c <= repeat (down) @(posedge clk) 1;
    d <= repeat (half) @(posedge clk) 1;
  end
  initial e = repeat (-0.6) @(posedge clk) 1;
  initial f = repeat (2.4) @(posedge clk) 1;
  initial g = repeat (2.5) @(posedge clk) 1;
  initial begin
    #1;
    for (int n = 0; n <= 3; n++) begin
      $display("edges=%0d nonblocking -1.4:%0d 1.6:%0d 2.4:%0d 2.5:%0d", n, a, b, c, d);
      $display("edges=%0d blocking -0.6:%0d 2.4:%0d 2.5:%0d", n, e, f, g);
      clk = 0;
      #1 clk = 1;
      #1;
    end
  end
endmodule
