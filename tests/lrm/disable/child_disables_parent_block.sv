// A child process can disable the block its parent is executing: the child ends with
// the block, and the parent resumes after it (9.6, 9.6.2).
module top;
  initial begin
    begin : blk
      fork
        begin
          #5 disable blk;
          $display("rest of child");
        end
      join_none
      #10 $display("blk finished");
    end
    $display("after blk at %0d", $time);
  end
endmodule
