// 9.7: kill() on a FINISHED process still ends its live descendants.
module t;
  process p;

  initial begin
    fork
      begin
        p = process::self();
        fork
          #10 $display("child ran");
        join_none
      end
    join
    #1 p.kill();
    #20 $display("done");
  end
endmodule
