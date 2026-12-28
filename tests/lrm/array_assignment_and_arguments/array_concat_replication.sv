// 10.10.1: an unpacked array concatenation cannot be a replication.
module top;
  int A9 [1:9];
  initial A9 = {9{1}};
endmodule
