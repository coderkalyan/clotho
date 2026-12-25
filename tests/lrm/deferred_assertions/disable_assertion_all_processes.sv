// 16.4.4: disabling an assertion cancels any pending report of it, whichever process
// queued it. The next execution reports again.
module top;
  function void check();
    p: assert #0 (0) else $display("p report");
  endfunction
  initial #1 check();
  initial #1 check();
  initial begin
    #1;
    #0 disable check.p;
    $display("disabled");
    #1 $display("time 2");
    check();
    #1 $finish;
  end
endmodule
