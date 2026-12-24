// Array dimensions are compared one by one; an equal number of elements in all
// is not enough.
module child(input var int p[2][3]);
endmodule

module top;
  int a[3][2];
  child c(a);
endmodule
