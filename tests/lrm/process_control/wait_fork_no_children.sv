// 9.6.1: with no child left to terminate, wait fork does not block.
module t;
  initial begin
    wait fork;
    $display("no child yet: returned at %0d", $time);
    fork
      #5;
    join
    wait fork;
    $display("child already terminated: returned at %0d", $time);
  end
endmodule
