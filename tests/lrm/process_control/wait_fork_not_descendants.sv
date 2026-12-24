// 9.6.1: wait fork does not wait for grandchildren. The child is the inner fork
// statement, which terminates as soon as it has spawned the grandchild.
module t;
  initial begin
    fork
      fork
        #10 $display("grandchild done at %0d", $time);
      join_none
    join_none
    wait fork;
    $display("wait fork returned at %0d", $time);
  end
endmodule
