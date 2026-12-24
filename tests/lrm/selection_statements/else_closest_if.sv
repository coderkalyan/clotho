// 12.4: an else goes with the closest previous if that lacks one.
module top;
  task check(logic a, logic b);
    $display("a=%b b=%b", a, b);
    if (a)
      if (b) $display("both");
    else $display("else");
  endtask

  initial begin
    check(1, 0);
    check(0, 0);
  end
endmodule
