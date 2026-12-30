// 11.4.14.3, 11.4.14.1: an unpack gives an unpacked union the bits of its first-declared member only.
module top;
  struct {
    byte head;
    union {
      byte first;
      shortint larger;
    } u;
    byte tail;
  } s;
  logic [23:0] r;
  initial begin
    {>>{s}} = 24'h112233;
    $display("unpacked %h %h %h", s.head, s.u.first, s.tail);
    r = {>>{s}};
    $display("packed %h", r);
  end
endmodule
