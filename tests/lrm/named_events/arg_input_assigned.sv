// 15.5.5, 13.5.1: an input event argument is a variable of the task. Assigning
// another event to it leaves the variable passed unchanged.
module t;
   event a, other;
   event a0 = a;
   task replace(event ev);
      ev = other;
      $display("inside: %b", ev == other);
   endtask
   initial begin
      replace(a);
      $display("outside: %b %b", a == other, a == a0);
   end
endmodule
