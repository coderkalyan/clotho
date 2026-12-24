// 9.7, 9.3.2: a process suspended and resumed while its child runs still waits for join.
module t;
  process p;

  initial begin
    p = process::self();
    fork
      #10;
    join
    $display("join returned at %0d", $time);
  end

  initial begin
    #1 p.suspend();
    #4 p.resume();
  end
endmodule
