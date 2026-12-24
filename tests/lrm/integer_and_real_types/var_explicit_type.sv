// 6.8: var may precede a data type and changes nothing about it.
module top;
  var byte      b;
  var reg [3:0] r;
  var real      d;
  var int       i = 7;
  initial begin
    $display("initial %0d %b %.1f %0d", b, r, d, i);
    b = 8'hff;
    d = 2.5;
    $display("assigned %0d %.1f", b, d);
  end
endmodule
