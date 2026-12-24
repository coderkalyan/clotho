// 9.7, 9.6.3, 9.6.2. This is a ruling, the clauses can be read otherwise: a process whose
// outermost block is disabled ends as KILLED, whoever disables it. After a nested block
// the process goes on and can end as FINISHED, and an always procedure starts over.
module t;
  process p[6];
  int passes = 0;

  function void show(string what, process q);
    process::state s;
    s = q.status();
    $display("%s: %s", what, s.name());
  endfunction

  initial
    fork
      begin : branch_by_itself
        p[0] = process::self();
        disable branch_by_itself;
      end
      begin : branch_by_another
        p[1] = process::self();
        #10;
      end
    join

  initial begin : initial_by_itself
    p[2] = process::self();
    disable initial_by_itself;
  end

  initial begin : initial_by_another
    p[3] = process::self();
    #10;
  end

  initial begin
    p[4] = process::self();
    begin : nested
      disable nested;
    end
    #1;
  end

  always begin : repeated
    p[5] = process::self();
    passes = passes + 1;
    #10;
  end

  initial begin
    #1;
    disable branch_by_another;
    disable initial_by_another;
    disable repeated;
    #1;
    show("fork branch, by itself", p[0]);
    show("fork branch, by another process", p[1]);
    show("initial, by itself", p[2]);
    show("initial, by another process", p[3]);
    show("nested block", p[4]);
    show("always", p[5]);
    $display("passes of always: %0d", passes);
    $finish;
  end
endmodule
