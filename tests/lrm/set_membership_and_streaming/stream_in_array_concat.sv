// 11.4.14, 10.10: an item of an unpacked array concatenation needs a type of its own, so a stream there needs a cast.
module top;
  byte b = 8'h01;
  logic [15:0] v = 16'h1234;
  byte q [$];
  initial q = {b, {<<8{v}}};
endmodule
