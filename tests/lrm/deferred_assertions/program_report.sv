// 16.4.1, 24.3.1: program code runs in the Reactive region, after the Observed region has
// passed. Its report still matures in the same time step.
module top;
  program p;
    bit a;
    function void report();
      $display("a1 fail at %0d", $time);
    endfunction
    initial begin
      #1;
      a1: assert #0 (a) else report();
      $display("after a1");
      #1 $display("time 2");
    end
  endprogram
endmodule
