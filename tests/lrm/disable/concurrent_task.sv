// Disabling a task does not flush the pending concurrent assertion instances of the
// procedure that called it (16.14.6.4).
module top;
  bit clk;

  task t;
    disable t;
    $display("rest of t");
  endtask

  initial begin : p
    #5;
    a1: assert property (@(posedge clk) 1'b0) else $display("a1 failed");
    t();
    #10 $display("done");
  end

  initial
    #10 clk = 1;
endmodule
