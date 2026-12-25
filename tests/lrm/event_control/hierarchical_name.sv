// 9.4 syntax and 23.6: an event control takes a hierarchical name, with or
// without parentheses.
module sub;
  int n = 0;
  logic q = 0;
endmodule

module top;
  sub u();

  always @u.n $display("n changed at %0d", $time);
  always @(posedge u.q) $display("q rose at %0d", $time);

  initial begin
    #1 u.n = 1;
    #1 u.q = 1;
  end
endmodule
