// 11.4.14.1: the procedure is recursive, so a real member of a struct operand is an error.
module top;
  struct {
    byte a;
    real r;
  } s;
  byte q [$];
  initial q = {>>{s}};
endmodule
