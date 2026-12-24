// 13.4.3: a constant function shall not be declared in a generate block. Function
// and call are on one line, as either may be reported.
module top;
  if (1) begin : g
    function int f(); return 3; endfunction localparam int P = f();
  end

  initial $display("done");
endmodule
