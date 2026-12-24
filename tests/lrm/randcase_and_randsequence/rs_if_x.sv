// 18.17.2: x is not true, so the production after else is generated.
module top;
  logic v;

  initial begin
    v = 1'bx;
    randsequence (main)
      main : if (v) yes else no ;
      yes  : { $display("yes"); } ;
      no   : { $display("no"); } ;
    endsequence
  end
endmodule
