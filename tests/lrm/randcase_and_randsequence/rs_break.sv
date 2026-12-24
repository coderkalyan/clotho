// 18.17.6: break in a code block leaves the whole randsequence block at once,
// from however deep a production. The next execution is not affected.
module top;
  task run(input bit full);
    randsequence (main)
      main    : write done ;
      write   : setup data ;
      setup   : { $display("setup"); if (full) break; $display("not full"); } command ;
      command : { $display("command"); } ;
      data    : { $display("data"); } ;
      done    : { $display("done"); } ;
    endsequence
    $display("next statement");
  endtask

  initial begin
    run(1);
    run(0);
  end
endmodule
