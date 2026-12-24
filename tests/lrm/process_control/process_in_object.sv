// 9.7: a process handle can be a class member and a task argument.
class job;
  process p;
endclass

module t;
  job j;
  process::state s;

  task stop(input process q);
    q.kill();
  endtask

  initial begin
    j = new;
    fork
      begin
        j.p = process::self();
        #10 $display("stopped process ran");
      end
    join_none
    #1 stop(j.p);
    s = j.p.status();
    $display("%s", s.name());
  end
endmodule
