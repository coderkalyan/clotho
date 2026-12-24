// 9.6.1, 9.7: a killed child has terminated, so it releases wait fork.
module t;
  process child;

  initial begin
    fork
      begin
        child = process::self();
        #10 $display("killed child ran");
      end
    join_none
    wait fork;
    $display("wait fork returned at %0d", $time);
  end

  initial #3 child.kill();
endmodule
