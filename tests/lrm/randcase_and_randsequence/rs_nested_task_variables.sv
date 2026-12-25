// 18.17, 6.21: a randsequence in a code block of another one reads and writes the
// formal and the local variable of the automatic task around both.
module top;
  task automatic run(int step);
    int total = 100;
    randsequence (outer)
      outer : a a ;
      a     : {
                randsequence (inner)
                  inner : b c ;
                  b     : { total += step; $display("inner: total=%0d", total); } ;
                  c     : { step++; } ;
                endsequence
              } ;
    endsequence
    $display("task: total=%0d step=%0d", total, step);
  endtask

  initial run(3);
endmodule
