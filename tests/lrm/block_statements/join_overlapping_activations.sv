// Two activations of one fork overlap; each join waits for its own processes,
// in an automatic task and in a static one.
module m;
  task automatic t(int d);
    fork
      #d;
      #(3 * d);
    join
    $display("%0d automatic: t(%0d)", $time, d);
  endtask
  task st;
    fork
      #2;
      #6;
    join
    $display("%0d static", $time);
  endtask
  initial begin
    t(2);
    #14 st();
  end
  initial begin
    t(5);
    #8 st();
  end
endmodule
