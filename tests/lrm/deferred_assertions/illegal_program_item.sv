// 24.3: a program has no module_common_item, so no static deferred assertion.
module top;
  program p;
    bit a = 1;
    a1: assert #0 (a) else $display("a1 fail");
    initial begin
      #1 $display("time 1");
    end
  endprogram
endmodule
