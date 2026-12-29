// 9.2.2.2.1: always_comb is sensitive to an index in a stream target and to a with range in the source.
module top;
  logic [7:0] a [3] = '{8'h10, 8'h11, 8'h12};
  logic [7:0] m [2];
  logic [7:0] y;
  int i = 0;
  int j = 0;
  always_comb begin
    m = '{default: 8'h00};
    {>>{m[i], y}} = {>>{a with [j +: 2]}};
  end
  initial begin
    #1 $display("start %h %h %h", m[0], m[1], y);
    j = 1;
    #1 $display("range moved %h %h %h", m[0], m[1], y);
    i = 1;
    #1 $display("index moved %h %h %h", m[0], m[1], y);
  end
endmodule
