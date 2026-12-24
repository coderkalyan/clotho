// 16.4, 16.4.1: each execution evaluates the expression at once and queues its own report,
// with its own argument values, when no flush point lies between them.
module top;
  int n;
  bit [3:0] failed;
  function automatic void mark(int i);
    failed[i] = 1;
  endfunction
  initial begin
    #1;
    for (int i = 0; i < 4; i++) begin
      n = i;
      a1: assert #0 (n == 1) else mark(i);
    end
    #1 $display("failed=%b", failed);
    $finish;
  end
endmodule
