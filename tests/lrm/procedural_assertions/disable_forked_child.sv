// 16.14.6.2, 16.14.6.4: disabling the outermost block of a forked child, or a block around the child,
// flushes the queue of the child. A sibling of the disabled child keeps its queue.
module t;
  bit clk;
  bit ok = 1;
  initial
    fork
      begin : own
        assert property (@(posedge clk) ok) $display("own block: not flushed");
        else $display("fail");
        #100;
      end
      begin : sibling
        assert property (@(posedge clk) ok) $display("sibling"); else $display("fail");
        #100;
      end
      #0 disable own;
    join
  initial begin : outer
    fork
      begin
        assert property (@(posedge clk) ok) $display("enclosing block: not flushed");
        else $display("fail");
        #100;
      end
    join
  end
  initial #0 disable outer;
  initial begin
    #10 clk = 1;
    #10 $display("done");
    $finish;
  end
endmodule
