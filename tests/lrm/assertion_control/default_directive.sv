// 20.11: without a directive_type, the task applies to assert, cover and assume.
module top;
  bit v = 1;

  task check;
    a1: assert (v) $display("assert");
    a2: assume (v) $display("assume");
    a3: cover (v) $display("cover");
  endtask

  initial begin
    $assertcontrol(4, 2);
    check;
    $display("done");
  end
endmodule
