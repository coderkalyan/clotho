// 20.10.1: a severity task called from a procedure is a run-time task, even in a selected generate block:
// it does not run at elaboration and may have arguments that are not constant.
module top;
  parameter int N = 4;
  int v = 3;
  if (N == 4) begin : g
    function void report();
      $error("v is %0d", v);
    endfunction
    initial begin
      if (v != 3) report();
      if (v != 3) $fatal(1, "v is %0d", v);
      $display("simulated");
    end
  end
endmodule
