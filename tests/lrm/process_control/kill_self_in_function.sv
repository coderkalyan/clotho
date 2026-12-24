// 13.4 c), 9.7: a function may kill the current process, which ends its caller too.
module t;
  process p;
  process::state s;

  function void stop();
    process me;
    me = process::self();
    me.kill();
    $display("function went on");
  endfunction

  initial begin
    fork
      begin
        p = process::self();
        stop();
        $display("caller went on");
      end
    join_none
    #1 s = p.status();
    $display("%s", s.name());
  end
endmodule
