// 11.4.14, 6.24.3: the stream is cast to an unpacked target, filling it from left to right.
module top;
  logic [23:0] a = 24'h112233;
  byte down [2:0];
  struct {
    byte first;
    shortint second;
  } s;
  initial begin
    down = {>>{a}};
    $display("array %h %h %h", down[2], down[1], down[0]);
    s = {>>{a}};
    $display("struct %h %h", s.first, s.second);
  end
endmodule
