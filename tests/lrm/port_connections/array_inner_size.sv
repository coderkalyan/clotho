// Every dimension of an array port must have the size of its counterpart; here
// only the second differs.
module child(input var int p[2][3]);
endmodule

module top;
  int a[2][4];
  child c(a);
endmodule
