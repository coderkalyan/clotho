// 16.3: an immediate assertion may stand where a concurrent one may not: in a task, a function, a
// class method and a final procedure.
module t;
  bit ok = 1;
  task check_task;
    assert (ok) $display("task"); else $display("fail");
  endtask
  function void check_function;
    assert (ok) $display("function"); else $display("fail");
  endfunction
  class C;
    function void check();
      assert (ok) $display("method"); else $display("fail");
    endfunction
  endclass
  C c = new;
  final
    assert (ok) $display("final"); else $display("fail");
  initial begin
    check_task();
    check_function();
    c.check();
    #10 $finish;
  end
endmodule
