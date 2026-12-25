// Blocking: a streaming target unpacks after the delay, at the index of that time.
module t;
  logic [7:0] m [0:1] = '{8'h00, 8'h00}, y = 8'h00;
  logic [15:0] src = 16'h1234;
  int i = 0;
  initial begin
    {<<8{m[i], y}} = #5 src;
    $display("%h %h %h", m[0], m[1], y);
  end
  initial begin
    #2 i = 1;
    src = 16'h5678;
  end
endmodule
