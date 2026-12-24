// 10.9: a typed pattern has the value a variable of the type would hold: the first expression is
// sign-extended to its element and the x and z bits of the second become 0 in a 2-state type.
module top;
  typedef bit [1:0][7:0] bytes_t;
  initial $display("%h", bytes_t'{4'sb1111, 4'b1x0z});
endmodule
