// 4.9.1, 11.4.14.4: a continuous assignment follows both the elements it streams and the variable in its with range.
module top;
  logic [7:0] a [4] = '{8'h10, 8'h11, 8'h12, 8'h13};
  int i = 0;
  logic [15:0] r;
  assign r = {>>{a with [i +: 2]}};
  initial begin
    #1 $display("start %h", r);
    i = 2;
    #1 $display("range moved %h", r);
    a[3] = 8'hAA;
    #1 $display("element changed %h", r);
  end
endmodule
