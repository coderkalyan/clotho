// 9.3.2, 9.7: join_any waits until any child terminates, and a killed child has.
module t;
  process child;

  initial begin
    fork
      begin
        child = process::self();
        #20 $display("killed child ran");
      end
      #15 $display("other child done at %0d", $time);
    join_any
    $display("join_any returned at %0d", $time);
  end

  initial #10 child.kill();
endmodule
