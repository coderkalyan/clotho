// The target still gives the right-hand side its width: the carry and the sign survive.
module t;
  logic [3:0] a = 4'hf, b = 4'h1, s1, s2 = 4'h7;
  logic c1, c2 = 1'b0;
  logic signed [3:0] n = -4'sd3;
  logic signed [7:0] w1, w2 = 8'sd0;
  initial begin
    {c1, s1} = #1 a + b;
    w1 = #1 n;
    $display("blocking %b %h %0d", c1, s1, w1);
    {c2, s2} <= #2 a + b;
    w2 <= #2 n;
    a = 4'h0;
    n = 4'sd0;
    #1 $display("pending %b %h %0d", c2, s2, w2);
    #2 $display("nonblocking %b %h %0d", c2, s2, w2);
  end
endmodule
