// 18.17.7: void may be written as the type of a production, with or without
// arguments, also of the top-level one.
module top;
  initial
    randsequence (main)
      void main         : hello show(3) ;
      void hello        : { $display("hello"); } ;
      void show (int n) : { $display("n=%0d", n); } ;
    endsequence
endmodule
