// 10.6.2: one operand of a released concatenation has mixed assignments.
module top;
  logic a = 1'b0;
  logic b;
  logic [1:0] v;
  assign v[0] = a;
  initial begin
    v[1] = 1'b1;
    release {b, v}; // illegal
  end
endmodule
