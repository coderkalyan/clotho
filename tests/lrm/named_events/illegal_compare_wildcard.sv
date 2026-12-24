// 15.5.5.3: wildcard equality is not among the operators allowed for events.
module t;
   event a, b;
   initial
      if (a ==? b) $display("different");
      else $display("same");
endmodule
