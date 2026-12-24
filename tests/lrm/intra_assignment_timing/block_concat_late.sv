// Blocking: indices inside a concatenation target are evaluated after the event.
module t;
  bit clk = 0;
  logic [3:0] a = 4'b0000, b = 4'b0000;
  logic [2:0] src = 3'b110;
  int i = 0;
  initial begin
    {a[i], b[i +: 2]} = @(posedge clk) src;
    $display("%b %b", a, b);
  end
  initial begin
    #2 i = 2;
    src = 3'b001;
    #2 clk = 1;
  end
endmodule
