// A branch that disables its own fork ends every branch, itself included, whether or
// not the others have started. The parent resumes once, after the join (9.6.2).
module top;
  initial begin
    fork : f
      begin
        disable f;
        $display("rest of branch 1");
      end
      #10 $display("branch 2 finished");
    join
    $display("after f at %0d", $time);
    #20 $display("still running at %0d", $time);
  end
endmodule
