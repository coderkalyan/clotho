// 9.6.3, 9.3.2: a child cannot start before the parent blocks, so a child disabled
// before that never runs.
module t;
  initial begin
    fork
      $display("child ran");
    join_none
    disable fork;
    #1 $display("done");
  end
endmodule
