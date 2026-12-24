// 6.5: an assignment to a variable declared as an input port.
module child(input var logic i);
  initial i = 1'b0;
endmodule

module top;
  logic a;
  child u (a);
endmodule
