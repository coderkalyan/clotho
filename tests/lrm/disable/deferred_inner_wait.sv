// Disabling a block that is not the outermost scope of its procedure does not flush
// pending deferred reports, even if the process was waiting on an event control in the
// block (16.4.2, 16.4.4). The #0 puts the disable after the process has reached @e and
// before the Observed region.
module top;
  event e;

  initial begin : p
    #5;
    begin : inner
      a1: assert #0 (1'b0) else $display("a1 failed");
      @e;
      $display("rest of inner");
    end
    #1 $display("done");
  end

  initial begin
    #5;
    #0 disable p.inner;
  end
endmodule
