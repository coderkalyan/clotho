// 11.4.14: a queue target grows by whole elements, each here a row of two bytes; the last row is zero-filled.
module top;
  byte rows [$][2];
  logic [23:0] v = 24'h112233;
  initial begin
    rows = {>>{v}};
    $display("rows %0d", rows.size());
    $display("row 0 %h %h", rows[0][0], rows[0][1]);
    $display("row 1 %h %h", rows[1][0], rows[1][1]);
  end
endmodule
