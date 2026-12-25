// 23.3.3.7, 10.3.3: the delay declared for the port's own net applies to a value
// arriving through the port. The tri1 dominates the wire outside, so the delay
// also holds if the two are merged.
module child(p);
  input p;
  tri1 #5 p;
endmodule

module top;
  logic d = 1'b0;
  wire w;
  assign w = d;
  child c(w);

  initial begin
    #10 d = 1'b1;
    #4 $display("after 4: %b", c.p);
    #2 $display("after 6: %b", c.p);
  end
endmodule
