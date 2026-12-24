// 15.5.5.3: relational operators are not among those allowed for events.
module t;
   event a, b;
   initial
      if (a < b) $display("different");
      else $display("same");
endmodule
