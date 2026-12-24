// 15.5.5.3 (ruling): ! is legal on an event, but the bitwise ~ is not.
module t;
   event a, b;
   initial
      if (~a) $display("different");
      else $display("same");
endmodule
