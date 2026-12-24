// 9.7: a child that kills its parent is a descendant of the target, so it has
// terminated before kill() could return to it.
module t;
  process parent, caller, sibling;

  function void show(string what, process q);
    process::state s;
    s = q.status();
    $display("%s: %s", what, s.name());
  endfunction

  initial begin
    parent = process::self();
    fork
      begin
        caller = process::self();
        #1 parent.kill();
        $display("caller went on");
      end
      begin
        sibling = process::self();
        #10 $display("sibling went on");
      end
    join
    $display("parent went on");
  end

  initial begin
    #20;
    show("parent", parent);
    show("caller", caller);
    show("sibling", sibling);
  end
endmodule
