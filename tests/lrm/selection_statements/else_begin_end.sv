// 12.4: a begin-end block around the inner if gives the else to the outer if.
module top;
  task check(logic a, logic b);
    $display("a=%b b=%b", a, b);
    if (a)
      begin
        if (b) $display("both");
      end
    else $display("else");
  endtask

  initial begin
    check(1, 0);
    check(0, 0);
  end
endmodule
