// 15.5.5, 13.5: output and inout event arguments are assigned to the caller's
// variables on return, which merges them with the events the task assigned.
module t;
   event src, e, a, b;
   event a0 = a, b0 = b;
   task get(output event ev);
      ev = src;
   endtask
   task automatic swap(inout event x, inout event y);
      event tmp;
      tmp = x;
      x = y;
      y = tmp;
   endtask
   initial begin
      get(e);
      $display("output: %b", e == src);
      swap(a, b);
      $display("inout: %b %b", a == b0, b == a0);
   end
endmodule
