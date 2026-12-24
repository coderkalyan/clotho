// 9.5: each initial, each always and each statement of a fork is its own thread.
module t;
  process p[6];
  event never;

  initial begin
    p[0] = process::self();
    fork
      p[1] = process::self();
      p[2] = process::self();
    join
    fork
      p[3] = process::self();
    join_none
  end

  initial p[4] = process::self();

  always begin
    p[5] = process::self();
    @never;
  end

  initial begin
    #1;
    for (int i = 0; i < 6; i++) begin
      if (p[i] == null) $display("thread %0d has no process", i);
      for (int j = i + 1; j < 6; j++)
        if (p[i] == p[j]) $display("threads %0d and %0d share a process", i, j);
    end
    $display("checked");
  end
endmodule
