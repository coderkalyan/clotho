// 18.17: each code block is a scope of its own, so x of the first block does
// not reach the second.
module top;
  int x;

  initial begin
    x = 5;
    randsequence (main)
      main : { int x = 1; $display("x=%0d", x); } { $display("x=%0d", x); } ;
    endsequence
  end
endmodule
