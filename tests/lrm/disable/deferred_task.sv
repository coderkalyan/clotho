// Disabling a task does not flush pending deferred reports, even of assertions in
// the task (16.4.4).
module top;
  task t;
    a1: assert #0 (1'b0) else $display("a1 failed");
    disable t;
    $display("rest of t");
  endtask

  initial begin : p
    #5 t();
    #1 $display("done");
  end
endmodule
