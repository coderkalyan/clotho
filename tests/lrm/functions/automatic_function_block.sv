// 6.21: a block in an automatic function is automatic: its variables are
// initialized on each entry to the block, not once per call.
module top;
  function automatic void f();
    for (int i = 0; i < 3; i++) begin
      int n;
      n++;
      $display("%0d", n);
    end
  endfunction

  initial f();
endmodule
