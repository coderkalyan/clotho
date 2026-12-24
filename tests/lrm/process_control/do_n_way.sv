// 9.7, 9.4.3: a child stores its handle in a variable of the automatic task that waits
// for it: an element of a dynamic array, as in the example of 9.7, or a plain variable.
module t;
  task automatic do_n_way(int N);
    process job[] = new [N];

    foreach (job[j])
      fork
        automatic int k = j;
        begin
          job[k] = process::self();
          #(10 * (k + 1)) $display("job %0d done at %0d", k, $time);
        end
      join_none

    foreach (job[j])
      wait (job[j] != null);
    $display("all started at %0d", $time);

    job[0].await();
    $display("await returned at %0d", $time);

    foreach (job[j]) begin
      if (job[j].status != process::FINISHED)
        job[j].kill();
    end
  endtask

  task automatic one_child();
    process p;

    fork
      begin
        p = process::self();
        #100 $display("child ran");
      end
    join_none
    wait (p != null);
    $display("handle seen at %0d", $time);
    p.kill();
  endtask

  initial begin
    do_n_way(3);
    one_child();
  end
endmodule
