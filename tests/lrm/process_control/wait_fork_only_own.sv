// 9.6.1: wait fork waits for children of the calling process, not for its siblings.
module t;
  initial
    fork
      #10 $display("sibling done at %0d", $time);
      begin
        #1;
        wait fork;
        $display("wait fork returned at %0d", $time);
      end
    join
endmodule
