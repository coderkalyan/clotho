// 18.17.7, 13.3: as in a task call, an output argument is copied out when the
// production ends.
module top;
  int v;

  initial
    randsequence (main)
      main             : set(v) { $display("v=%0d", v); } ;
      set (output int o) : { o = 7; } ;
    endsequence
endmodule
