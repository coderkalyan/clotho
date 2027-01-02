// 10.6.2, 23.3.3.2: the variable of the second instance's ref port has mixed assignments,
// the first instance's does not.
module child(ref logic [1:0] r);
  initial force r = 2'b01; // illegal
endmodule

module top;
  logic a = 1'b0;
  logic [1:0] plain;
  logic [1:0] mixed;
  assign mixed[0] = a;
  initial mixed[1] = 1'b1;
  child u1(.r(plain));
  child u2(.r(mixed));
endmodule
