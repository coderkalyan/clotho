// 9.6.3: disable fork spares the caller, its sibling and its parent.
module t;
  initial begin
    fork
      #10 $display("sibling done at %0d", $time);
      begin
        fork
          #5 $display("child ran");
        join_none
        #1 disable fork;
        $display("caller went on at %0d", $time);
      end
    join
    $display("parent went on at %0d", $time);
  end
endmodule
