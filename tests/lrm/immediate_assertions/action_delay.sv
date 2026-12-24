// 16.3: an action may consume time; it runs in the asserting process, which continues when it ends.
// 6.21: actions that overlap in two calls of an automatic task each keep their own variables.
module top;
  logic a = 0;
  task automatic check(int id);
    int t;
    assert (id == 0)
    else begin
      t = $time;
      #5 $display("%0d failed at %0d, reported at %0d", id, t, $time);
    end
  endtask
  initial begin
    #10;
    fork
      check(1);
      #2 check(2);
    join
    $display("joined at %0d", $time);
    assert (!a) #3 $display("passed, reported at %0d", $time);
    $display("last statement at %0d", $time);
  end
endmodule
