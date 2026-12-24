// 9.7: kill() reaches a grandchild whose own parent has already terminated.
module t;
  process p;

  initial begin
    fork
      begin
        p = process::self();
        fork
          fork
            #10 $display("grandchild ran");
          join_none
        join
        #10 $display("killed process ran");
      end
    join_none
    #1 p.kill();
    #20 $display("done");
  end
endmodule
