// With no process to wait for, no join keyword holds the parent.
// A fork that holds only a declaration is still a scope.
module m;
  initial begin : b
    #2;
    fork join
    $display("%0d: after join", $time);
    fork : f
      int hold;
    join
    $display("%0d: after join with a declaration", $time);
    fork join_none
    $display("%0d: after join_none", $time);
    // 9.3.2 (Table 9-1), by ruling: join_any with no process does not block.
    fork join_any
    $display("%0d: after join_any", $time);
  end
  initial begin
    #3 b.f.hold = 5;
    #1 $display("%0d: hold=%0d", $time, b.f.hold);
  end
endmodule
