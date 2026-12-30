// 9.4.2.2: @* includes an index and a with range that a stream target reads.
module top;
  logic [7:0] m [2] = '{8'h00, 8'h00};
  logic [7:0] y = 8'h00;
  logic [15:0] src = 16'h1234;
  int i = 0;
  byte d [];
  int n = 1;
  always @* {>>{m[i], y}} = src;
  always @* {>>{d with [0 +: n]}} = src;
  initial begin
    #1 i = 1;
    #1 $display("index %h %h", m[1], y);
    n = 2;
    #1 $display("with range %0d: %h %h", d.size(), d[0], d[1]);
  end
endmodule
