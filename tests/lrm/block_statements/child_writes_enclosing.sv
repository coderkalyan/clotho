// A process writes automatic variables of the scope around its fork, and the
// parent sees it. It also writes a variable of the fork, and its sibling sees
// that. "rest" runs after its call has returned and another began.
module m;
  task automatic t(string id);
    int n = 1;
    string s = "old";
    real r = 0.5;
    fork
      automatic string tag = id;
      #1 begin
        n = n + 1;
        tag = {tag, "1"};
        s = tag;
        r = r + 1;
      end
      #3 begin
        n = n + 10;
        $display("%0d %s rest: %0d", $time, tag, n);
      end
    join_any
    $display("%0d %s int: %0d", $time, id, n);
    $display("%0d %s string: %s", $time, id, s);
    $display("%0d %s real: %0.1f", $time, id, r);
  endtask
  task automatic joined;
    string s = "old";
    real r = 0.5;
    fork
      #1 begin
        s = "new";
        r = 2.5;
      end
    join
    $display("join string: %s", s);
    $display("join real: %0.1f", r);
  endtask
  initial begin
    t("a");
    t("b");
    #10;
    for (int i = 0; i < 2; i++) begin
      automatic int acc = 10 * i;
      fork
        #1 acc = acc + 1;
      join_none
      #2 $display("loop body: %0d", acc);
    end
    joined();
  end
endmodule
