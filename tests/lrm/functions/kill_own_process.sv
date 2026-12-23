// 13.4 c), 9.7: a function may kill the current process, which is the process
// that called the function.
module top;
  function void stop();
    process p;
    p = process::self();
    p.kill();
    $display("not reached in the function");
  endfunction

  initial begin
    $display("before");
    stop();
    $display("not reached in the caller");
  end

  initial #1 $display("other process");
endmodule
