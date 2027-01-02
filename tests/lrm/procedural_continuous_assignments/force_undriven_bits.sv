// 6.5, 10.6.2: bits that nothing assigns leave a variable with one kind of assignment. A
// release gives the continuously assigned bits back to their driver; the others keep the
// forced value.
module top;
  logic [7:0] v;
  logic [3:0] a = 4'h3;
  assign v[3:0] = a;
  initial begin
    #1 force v = 8'hff;
    #1 release v;
    #1 $display("%h", v);
  end
endmodule
