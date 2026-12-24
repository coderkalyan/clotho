// 9.7: when kill() returns, the process and all its descendants have terminated.
// The caller and the sibling of the killed process are unaffected.
module t;
  process p, child, grandchild;

  function void show(string what, process q);
    process::state s;
    s = q.status();
    $display("%s: %s", what, s.name());
  endfunction

  initial begin
    fork
      begin
        p = process::self();
        fork
          begin
            child = process::self();
            fork
              begin
                grandchild = process::self();
                #10 $display("grandchild ran");
              end
            join_none
            #10 $display("child ran");
          end
        join
        $display("killed process ran");
      end
      #10 $display("sibling done at %0d", $time);
    join_none
    #1 p.kill();
    show("process", p);
    show("child", child);
    show("grandchild", grandchild);
  end
endmodule
