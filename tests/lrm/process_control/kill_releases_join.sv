// 9.3.2, 9.7: join waits until every child terminates, and a killed child has.
module t;
  process child;

  initial begin
    fork
      begin
        child = process::self();
        #20 $display("killed child ran");
      end
      #5;
    join
    $display("join returned at %0d", $time);
  end

  initial #10 child.kill();
endmodule
