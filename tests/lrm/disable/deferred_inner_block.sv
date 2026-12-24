// Disabling a block that is not the outermost scope of the procedure does not flush
// pending deferred reports, even of assertions in that block (16.4.4).
module top;
  initial begin : p
    #5;
    begin : inner
      a1: assert #0 (1'b0) else $display("a1 failed");
      disable inner;
      $display("rest of inner");
    end
    #1 $display("done");
  end
endmodule
