// 10.9, 10.9.2: a pattern on the left deconstructs a structure, unpacked or packed, and nests as
// the structure does.
module top;
  struct { byte a; struct { int b; shortint c; } in; } s = '{1, '{2, 3}};
  struct packed { logic [3:0] a; logic [7:0] b; } p = 12'habc;
  byte x;
  int y;
  shortint z;
  logic [3:0] h;
  logic [7:0] l;
  initial begin
    '{x, '{y, z}} = s;
    $display("unpacked: x=%0d y=%0d z=%0d", x, y, z);
    '{h, l} = p;
    $display("packed: h=%h l=%h", h, l);
  end
endmodule
