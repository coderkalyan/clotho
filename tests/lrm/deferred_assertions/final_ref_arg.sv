// 16.4: a ref argument of a final deferred assertion has the value of the Postponed
// region, after all changes made in the reactive region set.
module top;
  int x;
  task set_x();
    x = 2;
    x <= 3;
  endtask
  function automatic void show(const ref int r);
    $display("ref=%0d", r);
  endfunction
  initial begin
    #1 x = 1;
    a1: assert #0 (0) else set_x();
    a2: assert final (0) else show(x);
    #1 $finish;
  end
endmodule
