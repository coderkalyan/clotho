// 11.4.14.1: an untagged unpacked union is streamed as its first-declared member only.
module top;
  union {
    byte first;
    int larger;
  } u;
  byte after = 8'h3C;
  logic [15:0] r;
  initial begin
    u.first = 8'hA5;
    r = {>>{u, after}};
    $display("%h", r);
  end
endmodule
