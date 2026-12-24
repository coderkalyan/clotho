// 9.6.3: a child ended in the first call does not release the join_any of the second.
module t;
  task get_first(int a, int b);
    fork
      #a;
      #b;
    join_any
    disable fork;
    $display("first child done at %0d", $time);
  endtask

  initial begin
    get_first(1, 10);
    get_first(30, 40);
  end
endmodule
