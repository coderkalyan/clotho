// 23.10.1: a defparam in one instance of an array may not target another instance of the array.
module leaf;
  parameter int P = 0;
endmodule
module holder;
  leaf l();
  defparam top.c[0].l.P = 1;
endmodule
module top;
  holder c[1:0]();
endmodule
