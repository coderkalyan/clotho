// 11.4.14.4, 11.4.14.3: a range of a descending array is unpacked from its left element, index 2 before index 1.
module top;
  byte down [3:0] = '{8'h33, 8'h32, 8'h31, 8'h30};
  initial begin
    {>>{down with [2:1]}} = 16'hAABB;
    $display("[2:1] %h %h %h %h", down[3], down[2], down[1], down[0]);
    {>>{down with [1 +: 2]}} = 16'hCCDD;
    $display("[1 +: 2] %h %h %h %h", down[3], down[2], down[1], down[0]);
  end
endmodule
