// 9.7: await() on a process that has already terminated has nothing to wait for.
module t;
  process p;

  initial p = process::self();

  initial begin
    #5 p.await();
    $display("await returned at %0d", $time);
  end
endmodule
