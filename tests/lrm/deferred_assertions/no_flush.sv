// 16.4.2: only the events it lists are flush points. In each process below, something else
// happens at time 1 while a report is pending, and the report still matures.
module top;
  bit ready = 1;
  bit e, g, clk;
  int n, v;
  mailbox #(int) mb = new;
  process victim;
  bit seen [1:9];
  task automatic mark(int i);
    seen[i] = 1;
  endtask
  default clocking cb @(posedge clk);
  endclocking

  initial begin
    #1;
    a1: assert #0 (0) else mark(1);
    #0;
  end
  initial begin
    #1;
    a2: assert #0 (0) else mark(2);
    fork
      #0;
    join
  end
  initial begin
    #1;
    a3: assert #0 (0) else mark(3);
    wait (ready);
  end
  initial begin
    #1;
    a4: assert #0 (0) else mark(4);
    n <= 1;
    wait (n == 2);
  end
  initial begin
    #1;
    a5: assert #0 (0) else mark(5);
    e <= 1;
    @(e iff g);
  end
  initial begin
    #1;
    a6: assert #0 (0) else mark(6);
    mb.get(v);
  end
  initial begin
    #1;
    #0 mb.put(1);
  end
  initial begin
    #1;
    fork
      begin
        a7: assert #0 (0) else mark(7);
        #5;
      end
    join_none
    #0 disable fork;
  end
  initial begin
    #1;
    fork
      begin
        victim = process::self();
        a8: assert #0 (0) else mark(8);
        #5;
      end
    join_none
    #0 victim.kill();
  end
  initial begin
    #1;
    a9: assert #0 (0) else mark(9);
    wait fork;
  end
  // The clocking block event comes in the Observed region, when observed reports have
  // matured, so only a final report can be flushed by mistake.
  initial begin
    #1;
    a10: assert final (0) else $display("resumes from ##1: reported");
    clk <= 1;
    ##1 $display("past ##1");
  end
  initial begin
    #2;
    $display("resumes from #0: %0d", seen[1]);
    $display("resumes from join: %0d", seen[2]);
    $display("wait, already true: %0d", seen[3]);
    $display("wait, changed but still false: %0d", seen[4]);
    $display("event with a false iff: %0d", seen[5]);
    $display("resumes from mailbox get: %0d", seen[6]);
    $display("ended by disable fork: %0d", seen[7]);
    $display("ended by kill: %0d", seen[8]);
    $display("wait fork, no children: %0d", seen[9]);
    $finish;
  end
endmodule
