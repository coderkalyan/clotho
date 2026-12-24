// Any labeled statement can be disabled, with the same behavior as a named block
// (9.3.5).
module top;
  initial begin : p
    s: #10 $display("s finished");
    $display("after s at %0d", $time);
  end

  initial
    #5 disable p.s;
endmodule
