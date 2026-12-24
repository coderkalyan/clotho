// 18.17.7: a repeated production appears once in the rule, so its value is no
// array. Each return assigns to it, and the last one stays.
module top;
  int count;

  initial
    randsequence (main)
      main  : repeat (5) c { $display("c=%0d", c); } ;
      int c : { count++; return count; } ;
    endsequence
endmodule
