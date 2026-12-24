// 11.4.14: a stream shall not be an operand in an expression without a cast.
module top;
  int a;
  int r;
  initial r = {<<byte{a}} + 1;
endmodule
