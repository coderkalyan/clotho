// Disabling a recursive task from its innermost activation disables all of them, so
// execution resumes after the outermost enable (9.6.2).
module top;
  task automatic t(input int n);
    if (n == 0)
      disable t;
    else
      t(n - 1);
    $display("rest of t %0d", n);
  endtask

  initial begin
    t(2);
    $display("after t");
  end
endmodule
