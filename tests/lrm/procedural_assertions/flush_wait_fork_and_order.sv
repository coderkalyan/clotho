// 16.14.6.2, 9.4.3: "wait fork" and wait_order are wait statements, so resuming from one that
// suspended the process flushes its queue.
module t;
  bit c1, c2;
  bit ok = 1;
  event e1, e2;
  initial begin
    assert property (@(posedge c1) ok) $display("before wait fork"); else $display("fail");
    fork
      #0;
    join_none
    wait fork;
    assert property (@(posedge c1) ok) $display("after wait fork"); else $display("fail");
  end
  initial begin
    assert property (@(posedge c2) ok) $display("before wait_order"); else $display("fail");
    wait_order (e1, e2);
    assert property (@(posedge c2) ok) $display("after wait_order"); else $display("fail");
  end
  initial begin
    #0 -> e1;
    #0 -> e2;
    #10 c1 = 1;
    #10 c2 = 1;
    #10 $finish;
  end
endmodule
