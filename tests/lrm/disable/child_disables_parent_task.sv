// A child process can disable the task that forked it: the child, its sibling and the
// task end, and the caller resumes (9.6, 9.6.2).
module top;
  task t;
    fork
      begin
        #5 disable t;
        $display("rest of child");
      end
      #10 $display("sibling finished");
    join
    $display("rest of t");
  endtask

  initial begin
    t();
    $display("after t at %0d", $time);
  end
endmodule
