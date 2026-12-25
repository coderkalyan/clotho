// 6.12, 9.4.2, 10.4.2, 23.3.3: a nonblocking change of a real passes through real
// ports and a continuous assignment with its fraction, and wakes @ when, and only
// when, the value changes. Both values round to 1.
module child (input var real i, output var real o);
  assign o = i * 2.0;
endmodule

module top;
  real r, o;
  child u (.i(r), .o(o));
  always @(o) $display("changed to %.2f", o);
  initial begin
    #1 r <= 1.25;
    #1 r <= 1.375;
    #1 r <= 1.375;
    #1 $display("done");
  end
endmodule
