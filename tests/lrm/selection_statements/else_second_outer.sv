// 12.4: the inner if already has an else, so the second else goes with the
// outer if.
module top;
  task check(logic a, logic b);
    $display("a=%b b=%b", a, b);
    if (a)
      if (b) $display("both");
      else $display("only a");
    else $display("not a");
  endtask

  initial begin
    check(1, 0);
    check(0, 1);
  end
endmodule
