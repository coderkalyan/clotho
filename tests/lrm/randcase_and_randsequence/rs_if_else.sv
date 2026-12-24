// 18.17.2: if generates the one production after it when the expression is
// true, otherwise the one after else, or nothing without an else.
module top;
  int v;

  initial begin
    v = 2;
    randsequence (main)
      main : if (v) yes else no if (v == 3) yes else no if (v == 3) yes last ;
      yes  : { $display("yes"); } ;
      no   : { $display("no"); } ;
      last : { $display("last"); } ;
    endsequence
  end
endmodule
