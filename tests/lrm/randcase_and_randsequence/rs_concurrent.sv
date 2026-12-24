// 18.17: randsequence creates an automatic scope, so two processes in the same
// one, here in a static task, do not share its arguments.
module top;
  int count;

  function int ticket();
    count++;
    return count;
  endfunction

  task run;
    randsequence (main)
      main         : show(ticket()) ;
      show (int n) : { #(n * 10); $display("n=%0d at %0d", n, $time); } ;
    endsequence
  endtask

  initial
    fork
      run();
      run();
    join
endmodule
