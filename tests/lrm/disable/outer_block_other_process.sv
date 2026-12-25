// Disabling a block while its process is inside a nested block resumes after the
// disabled block, not after the nested one. The nested block has then been left too,
// so disabling it has no effect (9.6.2).
module top;
  initial begin : p
    begin : outer
      begin : inner
        #10 $display("inner finished");
      end
      $display("after inner");
    end
    $display("after outer at %0d", $time);
    #20 $display("next delay ends at %0d", $time);
  end

  initial begin
    #5 disable p.outer;
    #2 disable p.outer.inner;
  end
endmodule
