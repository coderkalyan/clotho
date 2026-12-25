// A forward typedef is completed in its own scope, not by a type of an enclosing one.
module top;
  typedef int t;
  if (1) begin : g
    typedef t;
  end
  initial $display("done");
endmodule
