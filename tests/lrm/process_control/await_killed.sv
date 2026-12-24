// 9.7: await() also returns when the process is killed.
module t;
  process p;

  initial begin
    p = process::self();
    #10 $display("killed process ran");
  end

  initial begin
    #1 p.await();
    $display("await returned at %0d", $time);
  end

  initial #3 p.kill();
endmodule
