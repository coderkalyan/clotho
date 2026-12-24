// 16.4.3, 9.2.2.2: a static deferred assertion behaves as in an always_comb: it executes
// at time 0 and whenever a variable read inside a called function changes.
module top;
  bit v;
  function bit ok();
    return v;
  endfunction
  a1: assert #0 (ok()) $display("a1 pass"); else $display("a1 fail");
  initial begin
    #1 $display("time 1");
    v = 1;
    #1 $finish;
  end
endmodule
