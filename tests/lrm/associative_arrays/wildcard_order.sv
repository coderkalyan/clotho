// 7.8.1: wildcard entries are ordered numerically. Streaming (11.4.14.1) shows
// the order, since the traversal methods do not accept a wildcard array.
module top;
  byte a[*];
  bit [31:0] v;
  initial begin
    a[8'h20] = "B";
    a[12'h100] = "D";
    a[8'shFF] = "C";
    a[16'h9] = "A";
    v = {>>{a}};
    $display("%s", v);
  end
endmodule
