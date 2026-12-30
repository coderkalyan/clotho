// 11.4.14.4, Table 7-1: a pack range that passes the end of a fixed-size array gives x for the elements that are not there.
module top;
  logic [7:0] up [0:1] = '{8'h11, 8'h22};
  logic [7:0] down [1:0] = '{8'h22, 8'h11};
  int i = 1;
  logic [31:0] v;
  initial begin
    v = {>>{up with [i +: 3], 8'h55}};
    $display("%h", v);
    v = {>>{down with [i +: 3], 8'h55}};
    $display("%h", v);
  end
endmodule
