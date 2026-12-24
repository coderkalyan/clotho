// Disabling the block that is a loop body acts like continue: the step runs and
// the next iteration starts (9.6.2, examples 3 and 5).
module top;
  initial begin
    for (int i = 0; i < 3; i++) begin : body
      if (i == 1)
        disable body;
      $display("rest of body %0d", i);
    end
    $display("after loop");
  end
endmodule
