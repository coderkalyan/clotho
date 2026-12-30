// 11.4.14.4: one row of a two-dimensional array is a one-dimensional array, so a with applies to it.
module top;
  byte m [2][4] = '{'{8'h00, 8'h01, 8'h02, 8'h03}, '{8'h10, 8'h11, 8'h12, 8'h13}};
  logic [15:0] r;
  initial begin
    r = {>>{m[1] with [1:2]}};
    $display("packed %h", r);
    {>>{m[1] with [1:2]}} = 16'hAABB;
    $display("row 0 %h %h %h %h", m[0][0], m[0][1], m[0][2], m[0][3]);
    $display("row 1 %h %h %h %h", m[1][0], m[1][1], m[1][2], m[1][3]);
  end
endmodule
