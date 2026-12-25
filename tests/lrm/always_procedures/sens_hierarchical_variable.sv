// 9.2.2.2.1, 11.5.3: a hierarchical reference is a static prefix, so a variable
// read through one is in the list.
module sub;
  int v = 1;
endmodule

module top;
  int y;

  sub u();

  always_comb y = u.v;

  initial begin
    #1 u.v = 5;
    #1 $display("u.v changed: y=%0d", y);
  end
endmodule
