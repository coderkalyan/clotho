// 9.4.2.2: @* includes the streamed array and the variable that only the range of a with reads.
module top;
  logic [7:0] a [4] = '{8'h10, 8'h11, 8'h12, 8'h13};
  int i = 0;
  logic [15:0] r;
  always @* r = {>>{a with [i +: 2]}};
  initial begin
    #1 i = 1;
    #1 $display("range moved %h", r);
    a[2] = 8'hAA;
    #1 $display("element changed %h", r);
  end
endmodule
