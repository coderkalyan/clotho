// 9.4.5, 11.4.14: the stream is packed before the event control, so its size and value are those of that time.
module top;
  logic clk = 0;
  byte src [$] = '{8'h11, 8'h22};
  byte q [$];
  initial begin
    q = @(posedge clk) {<<8{src}};
    $write("%0d:", q.size());
    foreach (q[i]) $write(" %h", q[i]);
    $write("\n");
  end
  initial begin
    #5 src = '{8'h33, 8'h44, 8'h55};
    #5 clk = 1;
  end
endmodule
