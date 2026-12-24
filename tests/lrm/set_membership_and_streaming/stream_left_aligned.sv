// 11.4.14: a stream narrower than a fixed-size target is filled with zeros on the right, after re-ordering.
module top;
  byte a = 8'hA5;
  logic [23:0] b = 24'h112233;
  logic [11:0] vector;
  byte array [4];
  logic [31:0] reordered;
  initial begin
    vector = {>>{a}};
    $display("vector %h", vector);
    array = {>>{a, a}};
    $display("array %h %h %h %h", array[0], array[1], array[2], array[3]);
    reordered = {<<byte{b}};
    $display("re-ordered %h", reordered);
  end
endmodule
