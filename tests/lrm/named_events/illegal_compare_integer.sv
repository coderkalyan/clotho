// 15.5.5.3: an event is compared with another event or null, not an integer.
module t;
   event a, b;
   initial
      if (a != 1) $display("different");
      else $display("same");
endmodule
