// 16.14.6.2: neither "disable fork" nor kill() is a flush point, so the pending instances of a process
// that they end still mature.
module t;
  bit c1, c2;
  bit ok = 1;
  process child;
  initial begin
    fork
      begin
        assert property (@(posedge c1) ok) $display("disable fork"); else $display("fail");
        #100;
      end
    join_none
    #0 disable fork;
  end
  initial begin
    fork
      begin
        child = process::self();
        assert property (@(posedge c2) ok) $display("kill"); else $display("fail");
        #100;
      end
    join_none
    #0 child.kill();
  end
  initial begin
    #10 c1 = 1;
    #10 c2 = 1;
    #10 $display("done");
    $finish;
  end
endmodule
