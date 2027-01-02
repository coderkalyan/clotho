// 6.4, 10.6.2: a release takes the targets a force takes.
module top;
  struct { logic x; logic y; } s;
  initial release s; // illegal
endmodule
