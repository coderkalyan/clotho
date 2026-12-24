// A label on a for loop that declares its variable names the implicit block around
// the loop, not the body, so disabling it ends the loop (9.3.5, 12.7.1).
module top;
  initial begin
    lp: for (int i = 0; i < 3; i++) begin
      $display("pass %0d", i);
      if (i == 1)
        disable lp;
      $display("rest of pass %0d", i);
    end
    $display("after loop");
  end
endmodule
