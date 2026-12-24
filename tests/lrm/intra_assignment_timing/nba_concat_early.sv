// Nonblocking: indices inside a concatenation target are evaluated before the event.
module t;
  bit clk = 0;
  logic [3:0] a = 4'b0000, b = 4'b0000;
  logic [2:0] src = 3'b110;
  int i = 0;
  initial begin
    {a[i], b[i +: 2]} <= @(posedge clk) src;
    i = 2;
    src = 3'b001;
    #3 $display("t=3 %b %b", a, b);
    #1 clk = 1;
    #1 $display("t=5 %b %b", a, b);
  end
endmodule
