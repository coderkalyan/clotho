// 18.17, 18.17.2: the items of a list are generated in sequence, so the if
// expression sees what the items before it did.
module top;
  bit flag;

  initial
    randsequence (main)
      main : set if (flag) yes else no ;
      set  : { flag = 1; } ;
      yes  : { $display("yes"); } ;
      no   : { $display("no"); } ;
    endsequence
endmodule
