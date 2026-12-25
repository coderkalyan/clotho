// A process ended inside a block no longer executes it: disabling that block later has
// no effect, and does not resume the ended process after it (9.6.2, example 3).
module top;
  initial begin : p
    begin : outer
      fork : f
        begin : branch
          begin : inner
            #10 $display("inner finished");
          end
          $display("after inner");
        end
      join
    end
    $display("after outer at %0d", $time);
    #20 $display("done at %0d", $time);
  end

  initial begin
    #5 disable p.outer;
    #2 disable p.outer.f.branch.inner;
  end
endmodule
