// 6.5: a variable connected to an inout port.
module child(inout wire p);
  assign p = 1'b1;
endmodule

module top;
  logic v;
  child u (v);
endmodule
