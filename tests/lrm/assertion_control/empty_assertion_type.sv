// 20.11, Syntax 20-12: an empty assertion_type before a directive_type means every type.
module top;
  bit v = 1;

  initial begin
    $assertcontrol(4, , 2);
    a1: assert (v) $display("assert");
    a2: cover (v) $display("simple cover");
    a3: cover #0 (v) $display("deferred cover");
    #1 $display("done");
  end
endmodule
