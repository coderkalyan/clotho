// 18.17.5, 18.17.6: break ends all the sequences that rand join interleaves,
// and only for this execution. A task holds the randsequence, so that no loop
// encloses the break.
module top;
  bit broken, c_first;
  int a_count, late;

  task run;
    broken = 0;
    randsequence (main)
      main : rand join s1 s2 ;
      s1   : a b ;
      s2   : c d ;
      a    : { a_count++; broken = 1; break; } ;
      b    : { if (broken) late++; } ;
      c    : { if (broken) late++; else c_first = 1; } ;
      d    : { if (broken) late++; } ;
    endsequence
  endtask

  initial begin
    repeat (100)
      run();
    $display("a generated: %0d", a_count);
    $display("c before a seen: %0d", c_first);
    $display("generated after break: %0d", late);
  end
endmodule
