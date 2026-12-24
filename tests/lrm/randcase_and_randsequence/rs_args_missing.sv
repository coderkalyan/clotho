// 18.17.7, 13.5.3: as in a task call, an argument without a default shall be
// given.
module top;
  initial
    randsequence ()
      main         : show() ;
      show (int a) : { $display("a=%0d", a); } ;
    endsequence
endmodule
