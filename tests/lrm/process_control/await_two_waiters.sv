// 9.7: any process may await another, and every process that does is released.
module t;
  process p;

  initial begin
    p = process::self();
    #10;
  end

  initial begin
    #1;
    fork
      p.await();
      p.await();
    join
    $display("both returned at %0d", $time);
  end
endmodule
