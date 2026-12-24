// Arrays are assignment compatible only if their element types are equivalent, so
// elements are not extended one by one as a single vector would be.
module child(input var logic [7:0] p[2]);
endmodule

module top;
  logic [3:0] a[2];
  child c(a);
endmodule
