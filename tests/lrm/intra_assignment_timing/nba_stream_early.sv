// Nonblocking: a streaming target unpacks at the index from before the delay.
module t;
  logic [7:0] m [0:1] = '{8'h00, 8'h00}, y = 8'h00;
  logic [15:0] src = 16'h1234;
  int i = 0;
  initial begin
    {<<8{m[i], y}} <= #5 src;
    i = 1;
    src = 16'h5678;
    #4 $display("t=4 %h %h %h", m[0], m[1], y);
    #2 $display("t=6 %h %h %h", m[0], m[1], y);
  end
endmodule
