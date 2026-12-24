// 23.3.3: a string passes through input and output variable ports, and may change
// its length.
module child(input var string s, output string t);
  assign t = {s, "!"};
endmodule

module top;
  string s, t;
  child c(s, t);

  initial begin
    s = "ab";
    #1 $display("%s", t);
    s = "wxyz";
    #1 $display("%s", t);
  end
endmodule
